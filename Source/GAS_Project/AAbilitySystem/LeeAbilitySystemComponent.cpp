// Fill out your copyright notice in the Description page of Project Settings.


#include "LeeAbilitySystemComponent.h"

#include "Abilities/LeeGameplayAbility.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GameFramework/Pawn.h"
#include "GAS_Project/AAnimation/LeeAnimInstance.h"

ULeeAbilitySystemComponent::ULeeAbilitySystemComponent(const FObjectInitializer& ObjectInitializer)
	:Super(ObjectInitializer)
{
	InputPressedSpecHandles.Reset();
	InputReleasedSpecHandles.Reset();
	InputHeldSpecHandles.Reset();
	
	FMemory::Memset(ActivationGroupCounts, 0, sizeof(ActivationGroupCounts));
}

void ULeeAbilitySystemComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	//Temp Dell2g
	// if (ULeeGlobalAbilitySystem* GlobalAbilitySystem = UWorld::GetSubsystem<ULeeGlobalAbilitySystem>(GetWorld()))
	// {
	// 	GlobalAbilitySystem->UnregisterASC(this);
	// }

	Super::EndPlay(EndPlayReason);	
}

void ULeeAbilitySystemComponent::InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor)
{
	FGameplayAbilityActorInfo* ActorInfo = AbilityActorInfo.Get();
	check(ActorInfo);
	check(InOwnerActor);

	const bool bHasNewPawnAvatar = Cast<APawn>(InAvatarActor) && (InAvatarActor != ActorInfo->AvatarActor);

	Super::InitAbilityActorInfo(InOwnerActor, InAvatarActor);

	if (bHasNewPawnAvatar)
	{
		if (ULeeAnimInstance* LyraAnimInst = Cast<ULeeAnimInstance>(ActorInfo->GetAnimInstance()))
		{
			LyraAnimInst->InitializeWithAbilitySystem(this);
		}
		TryActivateAbilitiesOnSpawn();
	}

}

bool ULeeAbilitySystemComponent::IsActivationGroupBlocked(ELeeAbilityActivationGroup Group) const
{
	bool bBlocked = false;

	switch (Group)
	{
	case ELeeAbilityActivationGroup::Independent:
		// Independent abilities are never blocked.
			bBlocked = false;
		break;

	case ELeeAbilityActivationGroup::Exclusive_Replaceable:
	case ELeeAbilityActivationGroup::Exclusive_Blocking:
		// Exclusive abilities can activate if nothing is blocking.
		bBlocked = (ActivationGroupCounts[(uint8)ELeeAbilityActivationGroup::Exclusive_Blocking] > 0);
		break;

	default:
		checkf(false, TEXT("IsActivationGroupBlocked: Invalid ActivationGroup [%d]\n"), (uint8)Group);
		break;
	}

	return bBlocked;
}

// 26.11.11 추가 - Exclusive 그룹(Replaceable/Blocking) 어빌리티가 실행 중인지 — 보스 포효 대기 판정용
bool ULeeAbilitySystemComponent::HasActiveExclusiveAbility() const
{
	return ActivationGroupCounts[(uint8)ELeeAbilityActivationGroup::Exclusive_Replaceable] > 0
		|| ActivationGroupCounts[(uint8)ELeeAbilityActivationGroup::Exclusive_Blocking] > 0;
}

void ULeeAbilitySystemComponent::AddAbilityToActivationGroup(ELeeAbilityActivationGroup Group,
	ULeeGameplayAbility* LeeAbility)
{
	check(LeeAbility);
	check(ActivationGroupCounts[(uint8)Group] < INT32_MAX);

	ActivationGroupCounts[(uint8)Group]++;

	const bool bReplicateCancelAbility = false;

	switch (Group)
	{
	case ELeeAbilityActivationGroup::Independent:
		// Independent abilities do not cancel any other abilities.
			break;

	case ELeeAbilityActivationGroup::Exclusive_Replaceable:
	case ELeeAbilityActivationGroup::Exclusive_Blocking:
		CancelActivationGroupAbilities(ELeeAbilityActivationGroup::Exclusive_Replaceable, LeeAbility, bReplicateCancelAbility);
		break;

	default:
		checkf(false, TEXT("AddAbilityToActivationGroup: Invalid ActivationGroup [%d]\n"), (uint8)Group);
		break;
	}

	const int32 ExclusiveCount = ActivationGroupCounts[(uint8)ELeeAbilityActivationGroup::Exclusive_Replaceable] + ActivationGroupCounts[(uint8)ELeeAbilityActivationGroup::Exclusive_Blocking];
	if (!ensure(ExclusiveCount <= 1))
	{
		UE_LOG(LogLee, Error, TEXT("AddAbilityToActivationGroup: Multiple exclusive abilities are running."));
	}
}

void ULeeAbilitySystemComponent::CancelActivationGroupAbilities(ELeeAbilityActivationGroup Group,
	ULeeGameplayAbility* IgnoreAbility, bool bReplicateCancelAbility)
{
	auto ShouldCancelFunc = [this, Group, IgnoreAbility](const ULeeGameplayAbility* LeeAbility, FGameplayAbilitySpecHandle Handle)
	{
		return ((LeeAbility->GetActivationGroup() == Group) && (LeeAbility != IgnoreAbility));
	};

	CancelAbilitiesByFunc(ShouldCancelFunc, bReplicateCancelAbility);
}

void ULeeAbilitySystemComponent::CancelAbilitiesByFunc(TShouldCancelAbilityFunc ShouldCancelFunc,
	bool bReplicateCancelAbility)
{
	ABILITYLIST_SCOPE_LOCK();
	for (const FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
	{
		if (!AbilitySpec.IsActive())
		{
			continue;
		}

		ULeeGameplayAbility* LeeAbilityCDO = Cast<ULeeGameplayAbility>(AbilitySpec.Ability);
		if (!LeeAbilityCDO)
		{
			UE_LOG(LogLee, Error, TEXT("CancelAbilitiesByFunc: Non-LeeGameplayAbility %s was Granted to ASC. Skipping."), *AbilitySpec.Ability.GetName());
			continue;
		}

		PRAGMA_DISABLE_DEPRECATION_WARNINGS
				ensureMsgf(AbilitySpec.Ability->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::NonInstanced, TEXT("CancelAbilitiesByFunc: All Abilities should be Instanced (NonInstanced is being deprecated due to usability issues)."));
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
			
				// Cancel all the spawned instances.
				TArray<UGameplayAbility*> Instances = AbilitySpec.GetAbilityInstances();
		for (UGameplayAbility* AbilityInstance : Instances)
		{
			ULeeGameplayAbility* LeeAbilityInstance = CastChecked<ULeeGameplayAbility>(AbilityInstance);

			if (ShouldCancelFunc(LeeAbilityInstance, AbilitySpec.Handle))
			{
				if (LeeAbilityInstance->CanBeCanceled())
				{
					LeeAbilityInstance->CancelAbility(AbilitySpec.Handle, AbilityActorInfo.Get(), LeeAbilityInstance->GetCurrentActivationInfo(), bReplicateCancelAbility);
				}
				else
				{
					UE_LOG(LogLee, Error, TEXT("CancelAbilitiesByFunc: Can't cancel ability [%s] because CanBeCanceled is false."), *LeeAbilityInstance->GetName());
				}
			}
		}
	}
}


void ULeeAbilitySystemComponent::AbilityInputTagPressed(const FGameplayTag& InputTag)
{
	// UE_LOG(LogTemp, Warning, TEXT("AbilityInputTagPressed: %s"), *InputTag.ToString());

	// 26.12.11 추가 - 스킬 입력은 실행 중인 어빌리티(평타)가 먼저 받는다 (콤보 연계 예약).
	// 받았으면 일반 발동 큐에 넣지 않는다 → 같은 입력이 예약과 일반 발동으로 두 번 처리되지 않게 한다
	if (InputTag.MatchesTag(MyTags::Souls::InputTag_Skill) && TryRouteSkillInputToActiveAbility(InputTag))
	{
		return;
	}

	if (InputTag.IsValid())
	{
		for (const FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
		{
			if (AbilitySpec.Ability && (AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag)))
			{
				// UE_LOG(LogTemp, Warning, TEXT("  Found matching ability: %s, IsActive: %d"), 
		  // *AbilitySpec.Ability->GetName(), AbilitySpec.IsActive());
				
				InputPressedSpecHandles.AddUnique(AbilitySpec.Handle);
				InputHeldSpecHandles.AddUnique(AbilitySpec.Handle);
			}
		}
	}
}

// 26.12.11 추가 - 실행 중인 Lee 어빌리티에 스킬 입력을 넘긴다. 하나라도 받으면 true
bool ULeeAbilitySystemComponent::TryRouteSkillInputToActiveAbility(const FGameplayTag& InputTag)
{
	ABILITYLIST_SCOPE_LOCK();
	for (FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
	{
		if (!AbilitySpec.IsActive())
		{
			continue;
		}

		if (ULeeGameplayAbility* ActiveAbility = Cast<ULeeGameplayAbility>(AbilitySpec.GetPrimaryInstance()))
		{
			if (ActiveAbility->TryConsumeLinkInput(InputTag))
			{
				return true;
			}
		}
	}
	return false;
}

void ULeeAbilitySystemComponent::AbilityInputTagReleased(const FGameplayTag& InputTag)
{
	if (InputTag.IsValid())
	{
		for (const FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
		{
			if (AbilitySpec.Ability && (AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag)))
			{
				// Released에 추가하고, Held에서는 제거해준다
				InputReleasedSpecHandles.AddUnique(AbilitySpec.Handle);
				InputHeldSpecHandles.Remove(AbilitySpec.Handle);
			}
		}
	}
}

void ULeeAbilitySystemComponent::ProcessAbilityInput(float DeltaTime, bool bGamePaused)
{
	// 26.11.02 추가 - 넉다운 중에는 입력으로 어빌리티(공격·구르기·가드·포션·상호작용)를 실행하지 않는다 (이동만 허용)
	// 26.11.04 추가 - 사망 중/사망 후(보스전 관전 중)에도 입력을 막는다. 죽은 캐릭터의 공격과 서버로 가는 입력 RPC 폭주 방지
	if (HasMatchingGameplayTag(MyTags::Souls::Status_Downed)
		|| HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dying)
		|| HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dead))
	{
		InputPressedSpecHandles.Reset();
		InputReleasedSpecHandles.Reset();
		InputHeldSpecHandles.Reset();
		return;
	}
	
	static TArray<FGameplayAbilitySpecHandle> AbilitiesToActivate;
	AbilitiesToActivate.Reset();
	
	for (const FGameplayAbilitySpecHandle& SpecHandle : InputHeldSpecHandles)
	{
		if (const FGameplayAbilitySpec* AbilitySpec = FindAbilitySpecFromHandle(SpecHandle))
		{
			if (AbilitySpec->Ability && !AbilitySpec->IsActive())
			{
				// UE_LOG(LogTemp, Warning, TEXT("ProcessInput - Ability: %s, IsActive: %d"), 
			 //  *AbilitySpec->Ability->GetName(), AbilitySpec->IsActive());
				
				const ULeeGameplayAbility* LeeAbilityCDO = CastChecked<ULeeGameplayAbility>(AbilitySpec->Ability);

				if (LeeAbilityCDO->GetActivationPolicy() == ELeeAbilityActivationPolicy::WhileInputActive)
				{
					AbilitiesToActivate.AddUnique(AbilitySpec->Handle);
				}
			}
		}
	}
	
	for (const FGameplayAbilitySpecHandle& SpecHandle : InputPressedSpecHandles)
	{
		if (FGameplayAbilitySpec* AbilitySpec = FindAbilitySpecFromHandle(SpecHandle))
		{
			if (AbilitySpec->Ability)
			{
				// UE_LOG(LogTemp, Warning, TEXT("ProcessInput - Ability: %s, IsActive: %d"), 
			 //  *AbilitySpec->Ability->GetName(), AbilitySpec->IsActive());
				
				AbilitySpec->InputPressed = true;

				if (AbilitySpec->IsActive())
				{
					// 이미 Ability가 활성화되어 있을 경우, Input Event(InputPressed)만 호출
					// - AbilitySpecInputPressed 확인
					AbilitySpecInputPressed(*AbilitySpec);
				}
				else
				{
					const ULeeGameplayAbility* LeeAbilityCDO = CastChecked<ULeeGameplayAbility>(AbilitySpec->Ability);

					// ActivationPolicy가 OnInputTriggered 속성이면 활성화로 등록
					if (LeeAbilityCDO->GetActivationPolicy() == ELeeAbilityActivationPolicy::OnInputTriggered)
					{
						AbilitiesToActivate.AddUnique(AbilitySpec->Handle);
					}
				}
			}
		}
	}
	// 등록된 AbilitiesToActivate를 한꺼번에 등록 시작:
	for (const FGameplayAbilitySpecHandle& AbilitySpecHandle : AbilitiesToActivate)
	{
		// 모든 것이 잘 진행되었다면, CallActivate 호출로 BP의 Activate 노드가 실행될 것임
		TryActivateAbility(AbilitySpecHandle);
	}

	// 이번 프레임에 Release되었다면, 관련 GameplayAbility 처리:
	for (const FGameplayAbilitySpecHandle& SpecHandle : InputReleasedSpecHandles)
	{
		if (FGameplayAbilitySpec* AbilitySpec = FindAbilitySpecFromHandle(SpecHandle))
		{
			if (AbilitySpec->Ability)
			{
				AbilitySpec->InputPressed = false;
				if (AbilitySpec->IsActive())
				{
					AbilitySpecInputReleased(*AbilitySpec);
				}
			}
		}
	}
	// InputHeldSpecHandles은 InputReleasedSpecHandles 추가될때 제거된다!
	InputPressedSpecHandles.Reset();
	InputReleasedSpecHandles.Reset();
}

void ULeeAbilitySystemComponent::RemoveAbilityFromActivationGroup(ELeeAbilityActivationGroup Group,
	ULeeGameplayAbility* LeeAbility)
{
	check(LeeAbility);

	if (ActivationGroupCounts[(uint8)Group] > 0)
	{
		ActivationGroupCounts[(uint8)Group]--;
	}
	else
	{
		UE_LOG(LogLee, Warning, TEXT("RemoveAbilityFromActivationGroup: ActivationGroupCount is already 0 for Group [%d], Ability [%s]"),
			(uint8)Group, *LeeAbility->GetName());
	}
}

void ULeeAbilitySystemComponent::TryActivateAbilitiesOnSpawn()
{
	ABILITYLIST_SCOPE_LOCK();
	for (const FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
	{
		if (const ULeeGameplayAbility* LeeAbilityCDO = Cast<ULeeGameplayAbility>(AbilitySpec.Ability))
		{
			LeeAbilityCDO->TryActivateAbilityOnSpawn(AbilityActorInfo.Get(), AbilitySpec);
		}
	}
}

void ULeeAbilitySystemComponent::AbilitySpecInputPressed(FGameplayAbilitySpec& Spec)
{
	Super::AbilitySpecInputPressed(Spec);
	if (Spec.IsActive())
	{
		const UGameplayAbility* Instance = Spec.GetPrimaryInstance();
		FPredictionKey OriginalPredictionKey = Instance ? Instance->GetCurrentActivationInfo().GetActivationPredictionKey() : Spec.ActivationInfo.GetActivationPredictionKey();
		
		InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputPressed, Spec.Handle, OriginalPredictionKey);
		
	}
	
}

void ULeeAbilitySystemComponent::AbilitySpecInputReleased(FGameplayAbilitySpec& Spec)
{
	Super::AbilitySpecInputReleased(Spec);

	// UGameplayAbility::bReplicateInputDirectly는 지원하지 않는다
	// WaitInputRelease 능력 태스크가 작동하도록 복제된 이벤트를 사용
	if (Spec.IsActive())
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
			   const UGameplayAbility* Instance = Spec.GetPrimaryInstance();
		FPredictionKey OriginalPredictionKey = Instance ? Instance->GetCurrentActivationInfo().GetActivationPredictionKey() : Spec.ActivationInfo.GetActivationPredictionKey();
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

			   // InputReleased 이벤트를 호출합니다. 여기서는 복제되지 않습니다. 누군가 듣고 있다면 서버로 InputReleased 이벤트를 복제할 수 있습니다.
			   InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputReleased, Spec.Handle, OriginalPredictionKey);
	}

}
