// Fill out your copyright notice in the Description page of Project Settings.


#include "LeeGameplayAbility_Death.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Animation/AnimMontage.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AAbilitySystem/LeeAbilitySystemComponent.h"
#include "GAS_Project/ACharacter/LeeHealthComponent.h"
#include "GAS_Project/ACharacter/LeeCharacter.h"
#include "LeeGameplayAbility_FinisherVictim.h"
#include "TimerManager.h"

ULeeGameplayAbility_Death::ULeeGameplayAbility_Death(const FObjectInitializer& ObjectInitializer)
	:Super(ObjectInitializer)
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;

	bAutoStartDeath = true;

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		FAbilityTriggerData TriggerData;
		TriggerData.TriggerTag = MyTags::Souls::GameplayEvent_Death;
		TriggerData.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
		AbilityTriggers.Add(TriggerData);
		
	}
}

void ULeeGameplayAbility_Death::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	check(ActorInfo);

	ULeeAbilitySystemComponent* LeeASC = CastChecked<ULeeAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get());

	FGameplayTagContainer AbilityTypesToIgnore;
	AbilityTypesToIgnore.AddTag(MyTags::Souls::Ability_Behavior_SurvivesDeath);

	// 26.11.26 추가 - [진단] 사망 시 공격 등 다른 어빌리티가 실제로 취소되는지 (공격 중 사망 시 사망 몽타주 미재생 추적)
	const bool bWasAttacking = LeeASC->HasMatchingGameplayTag(MyTags::Souls::Status_Attack_Attacking);

	// 26.11.29 추가 - 띄워진 상태(공중·누움·기상)였는지 — 아래 CancelAbilities가 Airborne 어빌리티를 끝내며 태그를 떼므로 먼저 기억한다
	const bool bWasAirborne = LeeASC->HasMatchingGameplayTag(MyTags::Souls::Status_Airborne);

	LeeASC->CancelAbilities(nullptr, &AbilityTypesToIgnore, this);

	UE_LOG(LogLee, Log, TEXT("[DeathDiag] %s Death 활성화 (%s) 공격 중이었음=%d → 취소 후 공격 중=%d"),
		*GetNameSafe(ActorInfo->AvatarActor.Get()), HasAuthority(&ActivationInfo) ? TEXT("서버") : TEXT("클라"),
		bWasAttacking, LeeASC->HasMatchingGameplayTag(MyTags::Souls::Status_Attack_Attacking));

	SetCanBeCanceled(false);

	// Super를 먼저 호출하여 ActivationGroup 카운트를 증가시킨 후 ChangeActivationGroup 호출
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!ChangeActivationGroup(ELeeAbilityActivationGroup::Exclusive_Blocking))
	{
		UE_LOG(LogLee, Error, TEXT("ULeeGameplayAbility_Death::ActivateAbility: Ability [%s] failed to change activation group to blocking."), *GetName());
	}

	// 26.10.29 추가 - 사망 완료 시 이 어빌리티가 종료되도록 구독 (SetCanBeCanceled(false)라 Cancel로는 끝나지 않음)
	if (ULeeHealthComponent* HealthComponent = ULeeHealthComponent::FindHealthComponent(GetAvatarActorFromActorInfo()))
	{
		HealthComponent->OnDeathFinished.AddUniqueDynamic(this, &ThisClass::HandleDeathFinished);
	}

	if (bAutoStartDeath)
	{
		StartDeath();
	}

	// 26.11.17 수정 - 처형·암살 피해자로 죽으면 사망 몽타주를 재생하지 않고(처형 모션이 끊기지 않게)
	// 피해자 몽타주를 쓰러진 자세에서 멈춘 뒤, 그 시점부터 대기 → 페이드로 이어간다
	float MontageLength = 0.0f;
	if (LeeASC->HasMatchingGameplayTag(MyTags::Souls::Status_Finisher_Victim))
	{
		MontageLength = ULeeGameplayAbility_FinisherVictim::HoldDownedPose(LeeASC);
	}
	// 26.11.29 추가 - 띄워진 상태에서 죽으면 사망 몽타주(서 있는 자세에서 시작) 대신 래그돌 → 기존처럼 대기 후 디졸브
	else if (bWasAirborne)
	{
		if (ALeeCharacter* LeeCharacter = Cast<ALeeCharacter>(GetAvatarActorFromActorInfo()))
		{
			if (HasAuthority(&ActivationInfo))
			{
				LeeCharacter->MulticastStartRagdoll();
			}
		}
		MontageLength = 0.0f;
	}
	else
	{
		MontageLength = PlayDeathMontage(TriggerEventData);
	}

	// 26.11.03 추가 - 몽타주 종료 + 대기 후 페이드 시작. 액터 파괴는 서버가 결정한다
	// (AM_Death는 Auto Blend Out이 꺼져 있어 몽타주 완료 콜백이 오지 않으므로 몽타주 길이로 타이머를 건다)
	if (bFinishDeathAfterMontage && HasAuthority(&ActivationInfo))
	{
		const float FadeStartDelay = FMath::Max(MontageLength + DeathHoldTime, KINDA_SMALL_NUMBER);
		GetWorld()->GetTimerManager().SetTimer(DeathSequenceTimerHandle, this, &ThisClass::StartDeathFade, FadeStartDelay, false);
	}
}

// 사망 몽타주 재생 — 어빌리티가 먼저 끝나도(GA_Hero_Death는 바로 EndAbility) 몽타주는 계속 재생되도록 bStopWhenAbilityEnds=false
float ULeeGameplayAbility_Death::PlayDeathMontage(const FGameplayEventData* TriggerEventData)
{
	// 이벤트 데이터의 OptionalObject2는 const 포인터 — 몽타주 에셋을 읽기만 하므로 const를 떼서 태스크에 넘긴다
	UAnimMontage* DeathMontage = TriggerEventData
		? const_cast<UAnimMontage*>(Cast<UAnimMontage>(TriggerEventData->OptionalObject2))
		: nullptr;
	if (!DeathMontage)
	{
		return 0.0f;
	}

	UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
		this, NAME_None, DeathMontage, /*Rate*/1.0f, /*StartSection*/NAME_None, /*bStopWhenAbilityEnds*/false);
	MontageTask->ReadyForActivation();

	return DeathMontage->GetPlayLength();
}

// 모든 머신에 디졸브 페이드 시작을 알리고, 페이드가 끝나면 FinishDeath(→ 액터 숨김·파괴)를 호출하도록 예약 (서버)
void ULeeGameplayAbility_Death::StartDeathFade()
{
	if (ALeeCharacter* LeeCharacter = Cast<ALeeCharacter>(GetAvatarActorFromActorInfo()))
	{
		LeeCharacter->MulticastStartDeathFade(DeathFadeDuration);
	}

	const float FinishDelay = FMath::Max(DeathFadeDuration, KINDA_SMALL_NUMBER);
	GetWorld()->GetTimerManager().SetTimer(DeathSequenceTimerHandle, this, &ThisClass::FinishDeath, FinishDelay, false);
}

// 사망 완료 이벤트 수신 → 구독 해제 후 어빌리티 종료
void ULeeGameplayAbility_Death::HandleDeathFinished(AActor* OwningActor)
{
	if (ULeeHealthComponent* HealthComponent = ULeeHealthComponent::FindHealthComponent(OwningActor))
	{
		HealthComponent->OnDeathFinished.RemoveDynamic(this, &ThisClass::HandleDeathFinished);
	}

	// 26.11.26 추가 - [진단] 사망 완료 시 Death 어빌리티가 실제로 끝나는지 (리스폰 후 두 번째 사망 미활성 추적)
	UE_LOG(LogLee, Log, TEXT("[DeathDiag] %s 사망 완료 → Death 어빌리티 종료 시도 (활성=%d, ActorInfo=%d)"),
		*GetNameSafe(OwningActor), IsActive(), CurrentActorInfo != nullptr);

	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		UE_LOG(LogLee, Log, TEXT("[DeathDiag] %s 종료 후 활성=%d"), *GetNameSafe(OwningActor), IsActive());
	}
}

void ULeeGameplayAbility_Death::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{

	check(ActorInfo);

	// 26.11.03 추가 - 리셋 등으로 먼저 끝나면 예약된 페이드/FinishDeath가 다음에 스폰된 Pawn에 실행되지 않도록 정리
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeathSequenceTimerHandle);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);

	// 26.11.26 추가 - ActivateAbility에서 Exclusive_Blocking으로 바꾼 활성화 그룹을 원래 값(BP 기본값)으로 되돌린다.
	// 플레이어 ASC는 PlayerState에 있어 리스폰해도 같은 인스턴스를 다시 쓴다. 그룹이 Blocking으로 남아 있으면
	// 다음 사망 때 공격(Exclusive_Blocking) 중이면 CanActivateAbility가 막혀 사망 어빌리티가 켜지지 않았다.
	// (Super::EndAbility가 Blocking 카운트를 먼저 빼므로 그 뒤에 되돌려야 카운트가 어긋나지 않는다)
	if (!IsActive())
	{
		ActivationGroup = GetClass()->GetDefaultObject<ULeeGameplayAbility_Death>()->GetActivationGroup();
	}
}

void ULeeGameplayAbility_Death::StartDeath()
{
	if (ULeeHealthComponent* HealthComponent = ULeeHealthComponent::FindHealthComponent(GetAvatarActorFromActorInfo()))
	{
		if (HealthComponent->GetDeathState() == ELeeDeathState::NotDead)
		{
			HealthComponent->StartDeath();
		}
	}
}

void ULeeGameplayAbility_Death::FinishDeath()
{
	if (ULeeHealthComponent* HealthComponent = ULeeHealthComponent::FindHealthComponent(GetAvatarActorFromActorInfo()))
	{
		if (HealthComponent->GetDeathState() == ELeeDeathState::DeathStarted)
		{
			HealthComponent->FinishDeath();
		}
	}
}
