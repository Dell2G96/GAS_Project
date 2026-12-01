#include "LeeGameplayAbility_Guard.h"

#include "AbilitySystemComponent.h"
#include "GameFramework/Pawn.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Abilities/Tasks/AbilityTask_WaitInputRelease.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"
#include "GAS_Project/ACharacter/LeeDefenseComponent.h"

// 생성자 — Hold형 입력 정책 + 태그/그룹 설정
ULeeGameplayAbility_Guard::ULeeGameplayAbility_Guard(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InstancingPolicy   = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
	ActivationPolicy   = ELeeAbilityActivationPolicy::WhileInputActive;
	ActivationGroup    = ELeeAbilityActivationGroup::Independent;

	// 어빌리티 식별 태그 — DefenseComponent가 가드 브레이크 시 이 태그로 강제 취소한다
	AbilityTags.AddTag(MyTags::Souls::Ability_Guard);

	// 가드 상태 태그 — 활성 동안 자동 부여, 종료 시 자동 제거 (ABP GuardState 전환용)
	// 주의: RegenBlocked는 넣지 않는다 — 가드 유지 중에도 스태미나가 회복
	ActivationOwnedTags.AddTag(MyTags::Souls::Status_Guard_Active);

	// 회피 중/그로기 중에는 가드 시작 불가
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Dodge_Active);
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Groggy);
	// 26.11.29 추가 - 띄워진 동안(공중·누움·기상)에도 가드 불가 (가드는 Independent라 Airborne 그룹 차단이 닿지 않는다)
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Airborne);

	// 26.11.06 추가 - 부활 중 가드 입력 → 부활을 끊고 가드
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_Revive);
}

// 활성화 — 퍼펙트 윈도우 GE 적용 + 판정 이벤트/입력 해제 대기 등록
void ULeeGameplayAbility_Guard::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	// 스태미나가 0 이하이면 가드를 아예 시작할 수 없다 (지친 상태에서 방패를 들 수 없음)
	// 서버 권위 스태미나 값을 기준으로 판정한다 (ServerInitiated).
	if (UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
	{
		const float CurrentStamina = ASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute());
		if (CurrentStamina <= 0.0f)
		{
			EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
			return;
		}
	}

	// 가드는 시작 시 스태미나를 소모하지 않는다 (피격 시에만 ExecCalc가 소모)
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	// 1. 퍼펙트 가드 윈도우 — Duration GE가 만료되면 Guard.Perfect 태그 자동 제거
	PerfectGuardWindowHandle = ApplyDurationEffect(PerfectGuardWindowEffect, PerfectGuardWindow);

	// 2. 판정 이벤트 대기 (반복 수신 — 가드 유지 중 여러 번 맞을 수 있음)
	UAbilityTask_WaitGameplayEvent* GuardHitTask =
		UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
			this, MyTags::Souls::Event_Defense_GuardHit,
			/*OptionalExternalOwner*/nullptr, /*OnlyTriggerOnce*/false, /*OnlyMatchExact*/true);
	GuardHitTask->EventReceived.AddDynamic(this, &ThisClass::OnGuardHitEventReceived);
	GuardHitTask->ReadyForActivation();

	UAbilityTask_WaitGameplayEvent* PerfectGuardTask =
		UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
			this, MyTags::Souls::Event_Defense_PerfectGuard,
			/*OptionalExternalOwner*/nullptr, /*OnlyTriggerOnce*/false, /*OnlyMatchExact*/true);
	PerfectGuardTask->EventReceived.AddDynamic(this, &ThisClass::OnPerfectGuardEventReceived);
	PerfectGuardTask->ReadyForActivation();

	// 26.11.08 추가 - 퍼펙트 판정 시간 다시 열기 (가드를 계속 든 AI 방패 적이 타격 직전에 보낸다)
	UAbilityTask_WaitGameplayEvent* RefreshPerfectTask =
		UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
			this, MyTags::Souls::Event_Guard_RefreshPerfectWindow,
			/*OptionalExternalOwner*/nullptr, /*OnlyTriggerOnce*/false, /*OnlyMatchExact*/true);
	RefreshPerfectTask->EventReceived.AddDynamic(this, &ThisClass::OnRefreshPerfectWindowEventReceived);
	RefreshPerfectTask->ReadyForActivation();

	// 플레이어는 입력을 놓으면 종료하고, AI는 StateTree가 상태를 이탈할 때 종료한다.
	const APawn* Pawn = Cast<APawn>(GetAvatarActorFromActorInfo());
	if (!Pawn || Pawn->IsPlayerControlled())
	{
		UAbilityTask_WaitInputRelease* ReleaseTask =
			UAbilityTask_WaitInputRelease::WaitInputRelease(this, /*bTestAlreadyReleased*/true);
		ReleaseTask->OnRelease.AddDynamic(this, &ThisClass::OnInputReleased);
		ReleaseTask->ReadyForActivation();
	}
}

// 종료 — 퍼펙트 윈도우 GE 핸들 정리 (Guard.Active는 ActivationOwnedTags라 자동 제거)
void ULeeGameplayAbility_Guard::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	// 윈도우 GE가 아직 만료 전이면 명시적으로 제거 — 가드 온오프 반복 시 중복 잔류 방지
	UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (ASC && PerfectGuardWindowHandle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(PerfectGuardWindowHandle);
	}
	PerfectGuardWindowHandle.Invalidate();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

// 일반 가드 피격 — 플린치 몽타주를 고정 섹션(GuardHitSection)으로 재생, 가드는 유지
// 26.11.26 수정 - 락온 스탠스 분기 제거, 항상 같은 섹션
void ULeeGameplayAbility_Guard::OnGuardHitEventReceived(FGameplayEventData /*Payload*/)
{
	PlayGuardMontage(GuardFlinchMontage, GuardHitSection);
}

// 퍼펙트 가드 — 방향별 패리 몽타주 + 반격 윈도우 GE 적용 (공격자 처리는 DefenseComponent 담당)
// 26.11.29 수정 - 이벤트 EventMagnitude(칼이 들어온 쪽 각도, 서버가 정한 값)로 섹션 선택
void ULeeGameplayAbility_Guard::OnPerfectGuardEventReceived(FGameplayEventData Payload)
{
	PlayGuardMontage(GuardParryMontage, PickParrySection(Payload.EventMagnitude));

	// 반격 윈도우는 가드 종료 후에도 남아야 하므로 핸들을 보관하지 않는다 (Duration 만료에 맡김)
	ApplyDurationEffect(CounterWindowEffect, CounterWindowDuration);
}

// 26.11.29 수정 - 퍼펙트 가드 섹션 선택: 들어온 각도와 가장 가까운 ParryDirectionSections 줄.
// 각도가 없거나(NoParryAngle) 표가 비어 있으면 DefaultParrySection
FName ULeeGameplayAbility_Guard::PickParrySection(float Angle) const
{
	FName Section = DefaultParrySection;

	if (ULeeDefenseComponent::HasParryAngle(Angle))
	{
		float BestDelta = TNumericLimits<float>::Max();
		for (const FLeeParryDirectionSection& Entry : ParryDirectionSections)
		{
			// -180/180 경계를 넘는 차이도 짧은 쪽으로 잰다 (예: 170과 -170은 20도 차이)
			const float Delta = FMath::Abs(FMath::FindDeltaAngleDegrees(Angle, Entry.Angle));
			if (Delta < BestDelta)
			{
				BestDelta = Delta;
				Section = Entry.Section;
			}
		}
	}

	UE_LOG(LogLee, Log, TEXT("[Guard] 퍼펙트 가드 각도 = %s → 섹션 = %s (%s)"),
		ULeeDefenseComponent::HasParryAngle(Angle) ? *FString::Printf(TEXT("%.0f"), Angle) : TEXT("없음"),
		*Section.ToString(), GetActorInfo().IsNetAuthority() ? TEXT("Server") : TEXT("Client"));
	return Section;
}

// 26.11.26 추가 - 몽타주 재생 공통 헬퍼 (플린치/패리 공용).
// 섹션이 없는 몽타주(Enemy 가드처럼 Default 하나뿐)는 경고 없이 처음부터 재생한다.
// 26.11.26 수정 - 가드를 떼도(EndAbility) 몽타주를 끝까지 재생한다 (bStopWhenAbilityEnds=false).
//  공격·회피·피격 리액션은 자기 몽타주로 덮어써서 자연스럽게 끊는다
void ULeeGameplayAbility_Guard::PlayGuardMontage(UAnimMontage* Montage, FName Section)
{
	if (!Montage)
	{
		return;
	}

	const FName StartSection = (Montage->GetSectionIndex(Section) != INDEX_NONE) ? Section : NAME_None;

	UAbilityTask_PlayMontageAndWait* MontageTask =
		UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, NAME_None, Montage, /*PlayRate*/1.0f, StartSection, /*bStopWhenAbilityEnds*/false);
	MontageTask->ReadyForActivation();
}

// 입력 해제 — 가드 종료
void ULeeGameplayAbility_Guard::OnInputReleased(float /*TimeHeld*/)
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*Replicate*/true, /*WasCancelled*/false);
}

// 26.11.08 추가 - 퍼펙트 판정 시간 다시 열기: 남아 있는 윈도우 GE를 지우고 새로 적용한다
void ULeeGameplayAbility_Guard::OnRefreshPerfectWindowEventReceived(FGameplayEventData /*Payload*/)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC && PerfectGuardWindowHandle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(PerfectGuardWindowHandle);
	}
	PerfectGuardWindowHandle = ApplyDurationEffect(PerfectGuardWindowEffect, PerfectGuardWindow);
}

// SetByCaller Duration 방식 GE 적용 헬퍼 — BP 애셋의 Duration이 SetByCaller(Souls.SetByCaller.Duration)여야 한다
FActiveGameplayEffectHandle ULeeGameplayAbility_Guard::ApplyDurationEffect(
	TSubclassOf<UGameplayEffect> EffectClass, float Duration)
{
	if (!EffectClass || Duration <= 0.0f)
	{
		return FActiveGameplayEffectHandle();
	}

	FGameplayEffectSpecHandle SpecHandle = MakeOutgoingGameplayEffectSpec(EffectClass, GetAbilityLevel());
	if (!SpecHandle.IsValid())
	{
		return FActiveGameplayEffectHandle();
	}

	SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Duration, Duration);
	return ApplyGameplayEffectSpecToOwner(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, SpecHandle);
}
