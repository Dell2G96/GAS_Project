// 26.12.01 신규 - Enemy 전용 회피 어빌리티 (StateTree HitReact/Dodge 상태가 실행)

#include "LeeGameplayAbility_EnemyDodge.h"

#include "AbilitySystemComponent.h"
#include "TimerManager.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Pawn.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AAI/LeeTargetSelectionComponent.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"

// 생성자 — 태그/그룹/정책 설정 (가드처럼 서버에서 AI가 켠다)
ULeeGameplayAbility_EnemyDodge::ULeeGameplayAbility_EnemyDodge(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InstancingPolicy   = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
	ActivationGroup    = ELeeAbilityActivationGroup::Exclusive_Replaceable;

	// StateTree Dodge 상태가 이 태그로 찾아 켠다
	AbilityTags.AddTag(MyTags::Souls::Ability_Dodge);

	// 회피 중 표시 — ExecCalc가 가드불가 공격의 무적 관통을 판단할 때 쓴다
	ActivationOwnedTags.AddTag(MyTags::Souls::Status_Dodge_Active);

	// 경직·그로기·띄워짐·넉다운 중에는 회피로 빠져나갈 수 없다
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_HitReact);
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Groggy);
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Airborne);
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Downed);

	// 가드 중이면 가드를 내리고 회피
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_Guard);
}

// 회피 몽타주가 하나도 없으면 켜지지 않는다 (몽타주를 아직 준비하지 않은 적)
bool ULeeGameplayAbility_EnemyDodge::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!DodgeMontages.ContainsByPredicate([](const UAnimMontage* Montage) { return Montage != nullptr; }))
	{
		return false;
	}
	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

// 활성화 — 비용 지불 → 타깃 바라보기 → 무작위 회피 몽타주 재생 + [서버] 무적 타이머 + 퍼펙트 회피 이벤트 대기
void ULeeGameplayAbility_EnemyDodge::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	// 26.12.02 추가 - [서버] 비용을 내기 전 스태미나를 기록해 둔다 (퍼펙트 회피 시 실제로 쓴 만큼 환급)
	UAbilitySystemComponent* OwnerASC = GetAbilitySystemComponentFromActorInfo();
	const bool bIsServer = ActorInfo && ActorInfo->IsNetAuthority();
	const float StaminaBeforeCost = (bIsServer && OwnerASC) ? OwnerASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()) : 0.f;
	DodgeStaminaSpent = 0.f;
	bStaminaRefunded = false;

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (bIsServer && OwnerASC)
	{
		DodgeStaminaSpent = FMath::Max(StaminaBeforeCost - OwnerASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()), 0.f);
	}

	TArray<UAnimMontage*> ValidMontages;
	for (UAnimMontage* Montage : DodgeMontages)
	{
		if (Montage)
		{
			ValidMontages.Add(Montage);
		}
	}
	UAnimMontage* SelectedMontage = ValidMontages[FMath::RandRange(0, ValidMontages.Num() - 1)];

	FaceCurrentTarget();

	// 1. 퍼펙트 회피 판정 이벤트 대기 (ExecCalc → DefenseComponent가 발송)
	UAbilityTask_WaitGameplayEvent* PerfectDodgeTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, MyTags::Souls::Event_Defense_PerfectDodge, /*OptionalExternalOwner*/nullptr, /*OnlyTriggerOnce*/true, /*OnlyMatchExact*/true);
	PerfectDodgeTask->EventReceived.AddDynamic(this, &ThisClass::OnPerfectDodgeEventReceived);
	PerfectDodgeTask->ReadyForActivation();

	// 2. 몽타주 재생 — 모든 종료 경로가 EndAbility로 모인다
	UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
		this, NAME_None, SelectedMontage, /*PlayRate*/1.0f);
	MontageTask->OnCompleted.AddDynamic(this, &ThisClass::OnMontageCompleted);
	MontageTask->OnBlendOut.AddDynamic(this, &ThisClass::OnMontageCompleted);
	MontageTask->OnInterrupted.AddDynamic(this, &ThisClass::OnMontageInterrupted);
	MontageTask->OnCancelled.AddDynamic(this, &ThisClass::OnMontageInterrupted);
	MontageTask->ReadyForActivation();

	// 3. [서버] 무적 시작/종료 타이머 — AnimNotify에 의존하지 않는다 (플레이어 회피와 같은 방식)
	if (ActorInfo->IsNetAuthority())
	{
		FTimerManager& TimerManager = GetWorld()->GetTimerManager();
		TimerManager.SetTimer(IFrameBeginTimerHandle, FTimerDelegate::CreateUObject(this, &ThisClass::OnIFrameBegin),
			FMath::Max(IFrameStartTime, KINDA_SMALL_NUMBER), /*bLoop*/false);
		TimerManager.SetTimer(IFrameEndTimerHandle, FTimerDelegate::CreateUObject(this, &ThisClass::OnIFrameEnd),
			FMath::Max(IFrameEndTime, KINDA_SMALL_NUMBER), /*bLoop*/false);
	}

	UE_LOG(LogLee, Log, TEXT("[HitReactAI] %s 회피 시작 Montage=%s"), *GetNameSafe(GetAvatarActorFromActorInfo()), *GetNameSafe(SelectedMontage));
}

// 종료 — 무적/퍼펙트 윈도우 GE와 타이머를 무조건 정리 (태그 누수 방지)
void ULeeGameplayAbility_EnemyDodge::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	CleanupDefenseWindows();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

// [서버] 무적 시작 — 무적 GE(핸들 보관) + 퍼펙트 회피 윈도우 GE
void ULeeGameplayAbility_EnemyDodge::OnIFrameBegin()
{
	if (InvincibleEffect)
	{
		const FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(InvincibleEffect, GetAbilityLevel());
		InvincibleHandle = ApplyGameplayEffectSpecToOwner(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, Spec);
	}
	else
	{
		UE_LOG(LogLee, Warning, TEXT("[LeeGA_EnemyDodge] InvincibleEffect가 비어 있습니다. BP에서 GE_DodgeInvincible을 지정해주세요."));
	}

	PerfectDodgeWindowHandle = ApplyDurationEffect(PerfectDodgeWindowEffect, PerfectDodgeWindow);
}

// [서버] 무적 종료 — 무적 GE만 핸들로 제거 (Status.Invincible은 처형 무적과 공유하므로 태그 직접 제거 금지)
void ULeeGameplayAbility_EnemyDodge::OnIFrameEnd()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (ASC && InvincibleHandle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(InvincibleHandle);
	}
	InvincibleHandle.Invalidate();
}

// 퍼펙트 회피 성공 — 반격 윈도우 GE(→ StateTree Counter 상태) + 잔상 GameplayCue
void ULeeGameplayAbility_EnemyDodge::OnPerfectDodgeEventReceived(FGameplayEventData /*Payload*/)
{
	ApplyDurationEffect(CounterWindowEffect, CounterWindowDuration);

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		FGameplayCueParameters CueParams;
		CueParams.Instigator = GetAvatarActorFromActorInfo();
		ASC->ExecuteGameplayCue(MyTags::Souls::GameplayCue_Dodge_Perfect, CueParams);
	}

	// 26.12.02 추가 - 퍼펙트 회피 보상: 이번 회피에 쓴 스태미나 환급 (플레이어와 같음)
	RefundDodgeStamina();

	UE_LOG(LogLee, Log, TEXT("[HitReactAI] %s 퍼펙트 회피 성공 → 반격 윈도우 %.1f초, 스태미나 환급 %.1f"),
		*GetNameSafe(GetAvatarActorFromActorInfo()), CounterWindowDuration, bStaminaRefunded ? DodgeStaminaSpent : 0.f);
}

// 26.12.02 추가 - [서버] 이번 회피에 쓴 스태미나를 GE로 돌려준다 (GE를 거쳐야 스탯셋의 0~Max 클램프와 HUD 갱신이 동작한다)
void ULeeGameplayAbility_EnemyDodge::RefundDodgeStamina()
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	if (!ActorInfo || !ActorInfo->IsNetAuthority() || bStaminaRefunded || DodgeStaminaSpent <= 0.f || !StaminaRefundEffect)
	{
		return;
	}
	bStaminaRefunded = true;

	const FGameplayEffectSpecHandle RefundSpec = MakeOutgoingGameplayEffectSpec(StaminaRefundEffect, GetAbilityLevel());
	if (RefundSpec.IsValid())
	{
		RefundSpec.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_StaminaDamage, DodgeStaminaSpent);
		ApplyGameplayEffectSpecToOwner(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, RefundSpec);
	}
}

// 몽타주 정상 완료
void ULeeGameplayAbility_EnemyDodge::OnMontageCompleted()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*Replicate*/true, /*WasCancelled*/false);
}

// 몽타주 끊김 (피격 리액션·반격 공격 등이 덮어씀)
void ULeeGameplayAbility_EnemyDodge::OnMontageInterrupted()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*Replicate*/true, /*WasCancelled*/true);
}

// 현재 타깃을 수평으로 바라보게 돌린다 (타깃이 없으면 그대로)
void ULeeGameplayAbility_EnemyDodge::FaceCurrentTarget() const
{
	APawn* Pawn = Cast<APawn>(GetAvatarActorFromActorInfo());
	if (!Pawn)
	{
		return;
	}

	const ULeeTargetSelectionComponent* Selection = ULeeTargetSelectionComponent::FindTargetSelectionComponent(Pawn->GetController());
	if (!Selection)
	{
		Selection = ULeeTargetSelectionComponent::FindTargetSelectionComponent(Pawn);
	}
	const AActor* Target = Selection ? Selection->GetCurrentTarget() : nullptr;
	if (!Target)
	{
		return;
	}

	const FVector ToTarget = (Target->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
	if (!ToTarget.IsNearlyZero())
	{
		Pawn->SetActorRotation(FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
	}
}

// 무적/퍼펙트 윈도우 GE 핸들 제거 + 타이머 해제
void ULeeGameplayAbility_EnemyDodge::CleanupDefenseWindows()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(IFrameBeginTimerHandle);
		World->GetTimerManager().ClearTimer(IFrameEndTimerHandle);
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (InvincibleHandle.IsValid())
		{
			ASC->RemoveActiveGameplayEffect(InvincibleHandle);
		}
		if (PerfectDodgeWindowHandle.IsValid())
		{
			ASC->RemoveActiveGameplayEffect(PerfectDodgeWindowHandle);
		}
	}
	InvincibleHandle.Invalidate();
	PerfectDodgeWindowHandle.Invalidate();
}

// SetByCaller Duration 방식 GE 적용 — GE 에셋의 Duration이 SetByCaller(Souls.SetByCaller.Duration)여야 한다
FActiveGameplayEffectHandle ULeeGameplayAbility_EnemyDodge::ApplyDurationEffect(TSubclassOf<UGameplayEffect> EffectClass, float Duration)
{
	if (!EffectClass || Duration <= 0.0f)
	{
		return FActiveGameplayEffectHandle();
	}

	const FGameplayEffectSpecHandle SpecHandle = MakeOutgoingGameplayEffectSpec(EffectClass, GetAbilityLevel());
	if (!SpecHandle.IsValid())
	{
		return FActiveGameplayEffectHandle();
	}

	SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Duration, Duration);
	return ApplyGameplayEffectSpecToOwner(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, SpecHandle);
}
