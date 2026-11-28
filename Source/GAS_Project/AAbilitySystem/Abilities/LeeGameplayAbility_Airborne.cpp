// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeGameplayAbility_Airborne.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/ACharacter/LeeDefenseComponent.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"

// 생성자 — Launch 이벤트 트리거 등록, 서버 전용, 띄워진 동안 공격 등 다른 Exclusive 어빌리티 차단
ULeeGameplayAbility_Airborne::ULeeGameplayAbility_Airborne(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InstancingPolicy   = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	ActivationGroup    = ELeeAbilityActivationGroup::Exclusive_Blocking;

	// 띄워진 동안 AI 이동·회전 정지 (LeeCharacterMovementComponent가 이 태그를 보고 속도·회전을 0으로 만든다)
	ActivationOwnedTags.AddTag(MyTags::Souls::Gameplay_MovementStopped);
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Death_Dying);

	// 26.11.29 추가 - 진행 중인 넉백·장판 힘(루트모션)이 띄우는 속도를 덮어쓰지 않도록, 띄우는 순간 끊고 떠 있는 동안 막는다.
	// (취소는 ActivateAbility의 LaunchCharacter보다 먼저 일어난다. 루트모션 정리가 띄우기 속도 적용보다 먼저 처리돼 띄우기 속도가 남는다)
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_Knockback);
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_ZoneForce);
	BlockAbilitiesWithTag.AddTag(MyTags::Souls::Ability_Knockback);
	BlockAbilitiesWithTag.AddTag(MyTags::Souls::Ability_ZoneForce);

	// 이미 떠 있는 동안 또 Launch가 와도 처음부터 다시 시작하지 않는다 (공중 재피격은 AirHit 이벤트로 처리)
	bRetriggerInstancedAbility = false;

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		FAbilityTriggerData TriggerData;
		TriggerData.TriggerTag = MyTags::Souls::Event_Combat_Launch;
		TriggerData.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
		AbilityTriggers.Add(TriggerData);
	}
}

// 활성화 — Status.Airborne 부착 → 공격자 반대쪽 위로 띄움 → 공중 재피격·착지 대기
void ULeeGameplayAbility_Airborne::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (!Character || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	bLanded = false;
	LaunchInstigator = TriggerEventData ? const_cast<AActor*>(TriggerEventData->Instigator.Get()) : nullptr;
	// 26.11.29 추가 - 띄운 타격 직후의 스태미나를 기억한다 (땅에서 맞았다면 바로 그로기였을 상황)
	bStaminaEmptyWhileAirborne = IsStaminaEmpty();

	SetStatusTag(MyTags::Souls::Status_Airborne, true);
	bAddedAirborneTag = true;

	// 공격자 → 피해자 방향(수평)으로 조금 밀면서 위로 띄운다
	FVector BackDirection = FVector::ZeroVector;
	if (const AActor* Attacker = LaunchInstigator.Get())
	{
		BackDirection = (Character->GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
	}
	const FVector LaunchVelocity = BackDirection * LaunchBackSpeed + FVector(0.0f, 0.0f, GetLaunchSpeedForHeight(LaunchHeight));
	Character->LaunchCharacter(LaunchVelocity, /*bXYOverride*/true, /*bZOverride*/true);

	UE_LOG(LogLee, Log, TEXT("[Airborne] %s 띄움 (높이 %.0f, 위 속도 %.0f)"),
		*GetNameSafe(Character), LaunchHeight, LaunchVelocity.Z);

	Character->LandedDelegate.AddUniqueDynamic(this, &ThisClass::OnLanded);

	UAbilityTask_WaitGameplayEvent* AirHitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, MyTags::Souls::Event_Combat_AirHit, /*OptionalExternalTarget*/nullptr, /*OnlyTriggerOnce*/false, /*OnlyMatchExact*/true);
	AirHitTask->EventReceived.AddDynamic(this, &ThisClass::OnAirHitEvent);
	AirHitTask->ReadyForActivation();

	GetWorld()->GetTimerManager().SetTimer(MaxAirTimeHandle, this, &ThisClass::OnMaxAirTimeReached, MaxAirTime, false);
}

// 종료 — 착지 구독·타이머 정리, 붙인 상태 태그 제거 (사망·처형 등으로 취소돼도 여기를 거친다)
void ULeeGameplayAbility_Airborne::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	if (ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
	{
		Character->LandedDelegate.RemoveDynamic(this, &ThisClass::OnLanded);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(MaxAirTimeHandle);
		World->GetTimerManager().ClearTimer(DownTimerHandle);
	}

	if (bAddedDownTag)
	{
		SetStatusTag(MyTags::Souls::Status_Airborne_Down, false);
		bAddedDownTag = false;
	}
	if (bAddedAirborneTag)
	{
		SetStatusTag(MyTags::Souls::Status_Airborne, false);
		bAddedAirborneTag = false;
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

// 높이(cm)만큼 오르는 데 필요한 위쪽 속도 = √(2·중력·높이)
float ULeeGameplayAbility_Airborne::GetLaunchSpeedForHeight(float Height) const
{
	const ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	const float Gravity = Movement ? FMath::Abs(Movement->GetGravityZ()) : 980.0f;
	return FMath::Sqrt(2.0f * Gravity * FMath::Max(Height, 0.0f));
}

// 공중에서 맞음 — 수평 이동을 멈추고 AirHitHeight만큼 다시 띄운다 (착지 후에는 무시)
void ULeeGameplayAbility_Airborne::OnAirHitEvent(FGameplayEventData Payload)
{
	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	if (bLanded || !Character)
	{
		return;
	}

	Character->LaunchCharacter(FVector(0.0f, 0.0f, GetLaunchSpeedForHeight(AirHitHeight)), /*bXYOverride*/true, /*bZOverride*/true);

	// 26.11.29 추가 - 공중에서 맞은 순간에도 스태미나 0을 기억한다 (한 번 0이었으면 착지 때 그로기)
	bStaminaEmptyWhileAirborne |= IsStaminaEmpty();

	// 다시 띄웠으므로 안전장치 시간도 새로 센다
	GetWorld()->GetTimerManager().SetTimer(MaxAirTimeHandle, this, &ThisClass::OnMaxAirTimeReached, MaxAirTime, false);
}

// 착지 — 스태미나 0이면 어빌리티를 끝내고 누운 그로기로, 아니면 Status.Airborne.Down을 붙이고 기상 예약
void ULeeGameplayAbility_Airborne::OnLanded(const FHitResult& Hit)
{
	if (bLanded || !IsActive())
	{
		return;
	}
	bLanded = true;

	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (ACharacter* Character = Cast<ACharacter>(Avatar))
	{
		Character->LandedDelegate.RemoveDynamic(this, &ThisClass::OnLanded);
	}
	GetWorld()->GetTimerManager().ClearTimer(MaxAirTimeHandle);

	// 띄워진 동안 스태미나가 0이었으면 착지 순간 그로기 (누운 채)
	// 26.11.29 수정 - 착지 순간 값만 보지 않고, 띄운 순간·공중 피격 때 0이었던 기록도 본다
	const bool bOutOfStamina = bStaminaEmptyWhileAirborne || IsStaminaEmpty();
	ULeeDefenseComponent* DefenseComp = Avatar ? Avatar->FindComponentByClass<ULeeDefenseComponent>() : nullptr;
	if (bOutOfStamina && DefenseComp)
	{
		UE_LOG(LogLee, Log, TEXT("[Airborne] %s 착지 — 스태미나 0 → 누운 그로기"), *GetNameSafe(Avatar));

		// 먼저 끝내서 Status.Airborne을 뗀다 (붙어 있으면 EnterGroggy가 착지 전으로 보고 보류한다)
		AActor* Instigator = LaunchInstigator.Get();
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		DefenseComp->EnterGroggyFromLanding(Instigator);
		return;
	}

	UE_LOG(LogLee, Log, TEXT("[Airborne] %s 착지 — %.1f초 누운 뒤 기상"), *GetNameSafe(Avatar), DownDuration);

	SetStatusTag(MyTags::Souls::Status_Airborne_Down, true);
	bAddedDownTag = true;

	if (DownDuration > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(DownTimerHandle, this, &ThisClass::StartGetUp, DownDuration, false);
	}
	else
	{
		StartGetUp();
	}
}

// MaxAirTime 안전장치 — 착지 콜백이 오지 않으면 착지한 것으로 처리한다
void ULeeGameplayAbility_Airborne::OnMaxAirTimeReached()
{
	UE_LOG(LogLee, Warning, TEXT("[Airborne] %s %.1f초 안에 착지하지 못해 착지로 처리합니다."),
		*GetNameSafe(GetAvatarActorFromActorInfo()), MaxAirTime);
	OnLanded(FHitResult());
}

// 누운 시간 끝 — 일어나기 몽타주 재생 (없으면 바로 종료)
void ULeeGameplayAbility_Airborne::StartGetUp()
{
	if (!GetUpMontage)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
		return;
	}

	UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
		this, NAME_None, GetUpMontage, /*Rate*/1.0f, /*StartSection*/NAME_None, /*bStopWhenAbilityEnds*/false);
	// 블렌드 아웃이 시작될 때 태그를 떼야 밑의 ABP가 미리 IDLE로 넘어가 있어 튀지 않는다
	MontageTask->OnBlendOut.AddDynamic(this, &ThisClass::OnGetUpFinished);
	MontageTask->OnCompleted.AddDynamic(this, &ThisClass::OnGetUpFinished);
	MontageTask->OnInterrupted.AddDynamic(this, &ThisClass::OnGetUpFinished);
	MontageTask->OnCancelled.AddDynamic(this, &ThisClass::OnGetUpFinished);
	MontageTask->ReadyForActivation();
}

// 일어나기 몽타주 끝 — 어빌리티 종료 (태그 제거 → AI 재개)
void ULeeGameplayAbility_Airborne::OnGetUpFinished()
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

// 26.11.29 추가 - 지금 스태미나가 0 이하인지
bool ULeeGameplayAbility_Airborne::IsStaminaEmpty() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	return ASC && ASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()) <= 0.0f;
}

// 상태 태그를 서버 태그 + 복제 태그로 함께 붙이거나 뗀다 (Status.Downed와 같은 방식)
void ULeeGameplayAbility_Airborne::SetStatusTag(const FGameplayTag& Tag, bool bAdd)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return;
	}

	if (bAdd)
	{
		ASC->AddLooseGameplayTag(Tag);
		ASC->AddReplicatedLooseGameplayTag(Tag);
	}
	else
	{
		ASC->RemoveLooseGameplayTag(Tag);
		ASC->RemoveReplicatedLooseGameplayTag(Tag);
	}
}
