// Fill out your copyright notice in the Description page of Project Settings.


#include "LeeGameplayAbility.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemLog.h"
#include "LeeAbilityCost.h"
#include "GAS_Project/AAbilitySystem/LeeAbilitySystemComponent.h"
#include "GAS_Project/ACharacter/LeeCharacter.h"
#include "GAS_Project/ACharacter/LeeHeroComponent.h"
#include "GAS_Project/APlayer/LeePlayerController.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"

#define ENSURE_ABILITY_IS_INSTANTIATED_OR_RETURN(FunctionName, ReturnValue)																				\
{																																						\
if (!ensure(IsInstantiated()))																														\
{																																					\
ABILITY_LOG(Error, TEXT("%s: " #FunctionName " cannot be called on a non-instanced ability. Check the instancing policy."), *GetPathName());	\
return ReturnValue;																																\
}																																					\
}


ULeeGameplayAbility::ULeeGameplayAbility(const FObjectInitializer& ObjectInitializer)
	:Super(ObjectInitializer)
{
	ActivationPolicy = ELeeAbilityActivationPolicy::OnInputTriggered;
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

}

void ULeeGameplayAbility::OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnGiveAbility(ActorInfo, Spec);

	K2_OnAbilityAdded();

	TryActivateAbilityOnSpawn(ActorInfo, Spec);
}

bool ULeeGameplayAbility::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!ActorInfo || !ActorInfo->AbilitySystemComponent.IsValid())
	{
		return false;
	}

	// 26.12.11 수정 - 그룹 검사 앞부분을 CanActivateIgnoringActivationGroup으로 분리 (검사 내용은 같음)
	if (!CanActivateIgnoringActivationGroup(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	ULeeAbilitySystemComponent* LeeASC = Cast<ULeeAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get());
	if (LeeASC && LeeASC->IsActivationGroupBlocked(ActivationGroup))
	{
		// Activation group is blocked
		return false;
	}

	return true;
}

// 26.12.11 추가 - 활성화 그룹을 뺀 발동 검사. 기본은 엔진 검사(태그·비용·쿨다운) 그대로, 파생 클래스가 추가 검사를 덧붙인다
bool ULeeGameplayAbility::CanActivateIgnoringActivationGroup(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!ActorInfo || !ActorInfo->AbilitySystemComponent.IsValid())
	{
		return false;
	}

	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void ULeeGameplayAbility::SetCanBeCanceled(bool bCanBeCanceled)
{
	Super::SetCanBeCanceled(bCanBeCanceled);
}


class ULeeAbilitySystemComponent* ULeeGameplayAbility::GetLeeAbilitySystemComponentFromActorInfo() const
{
	return (CurrentActorInfo ? Cast<ULeeAbilitySystemComponent>(CurrentActorInfo->AbilitySystemComponent.Get()) : nullptr);
}

class ALeePlayerController* ULeeGameplayAbility::GetLeePlayerControllerFromActorInfo() const
{
	return (CurrentActorInfo ? Cast<ALeePlayerController>(CurrentActorInfo->PlayerController.Get()) : nullptr);
}

class ALeeCharacter* ULeeGameplayAbility::GetLeeCharacterFromActorInfo() const
{
	return (CurrentActorInfo ? Cast<ALeeCharacter>(CurrentActorInfo->AvatarActor.Get()) : nullptr);
}

class ULeeHeroComponent* ULeeGameplayAbility::GetHeroComponentFromActorInfo() const
{
	return (CurrentActorInfo ? ULeeHeroComponent::FindHeroComponent(CurrentActorInfo->AvatarActor.Get()) : nullptr);
}

AController* ULeeGameplayAbility::GetControllerFromActorInfo() const
{
	if (CurrentActorInfo)
	{
		if (AController* PC = CurrentActorInfo->PlayerController.Get())
		{
			return PC;
		}

		AActor* TestActor = CurrentActorInfo->OwnerActor.Get();
		while (TestActor)
		{
			if (AController* C = Cast<AController>(TestActor))
			{
				return C;
			}

			if (APawn* Pawn = Cast<APawn>(TestActor))
			{
				return Pawn->GetController();
			}

			TestActor = TestActor->GetOwner();
		}
	}

	return nullptr;
	
}

void ULeeGameplayAbility::TryActivateAbilityOnSpawn(const FGameplayAbilityActorInfo* ActorInfo,
                                                    const FGameplayAbilitySpec& Spec) const
{
	if (ActorInfo && !Spec.IsActive() && (ActivationPolicy == ELeeAbilityActivationPolicy::OnSpawn))
	{
		UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get();
		const AActor* AvatarActor = ActorInfo->AvatarActor.Get();

		if (ASC && AvatarActor && !AvatarActor->GetTearOff() && (AvatarActor->GetLifeSpan() <= 0.f))
		{
			const bool bIsLocalExecution = (NetExecutionPolicy == EGameplayAbilityNetExecutionPolicy::LocalPredicted) || (EGameplayAbilityNetExecutionPolicy::LocalOnly);
			const bool bIsServerExecution = (NetExecutionPolicy == EGameplayAbilityNetExecutionPolicy::ServerOnly) || (NetExecutionPolicy == EGameplayAbilityNetExecutionPolicy::ServerInitiated);

			const bool bClientShouldActivate = ActorInfo->IsLocallyControlled() && bIsLocalExecution;

			const bool bServerShouldActivate = ActorInfo->IsNetAuthority() && bIsServerExecution;

			if (bClientShouldActivate || bServerShouldActivate)
			{
				ASC->TryActivateAbility(Spec.Handle);
			}
		}
	}
}

bool ULeeGameplayAbility::CanChangeActivationGroup(ELeeAbilityActivationGroup NewGroup) const
{
	if (!IsInstantiated() || !IsActive())
	{
		return false;
	}

	if (ActivationGroup == NewGroup)
	{
		return true;
	}

	ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponentFromActorInfo();
	check(LeeASC);

	if ((ActivationGroup != ELeeAbilityActivationGroup::Exclusive_Blocking) && LeeASC->IsActivationGroupBlocked(NewGroup))
	{
		// This ability can't change groups if it's blocked (unless it is the one doing the blocking).
		return false;
	}

	if ((NewGroup == ELeeAbilityActivationGroup::Exclusive_Replaceable) && !CanBeCanceled())
	{
		// This ability can't become replaceable if it can't be canceled.
		return false;
	}

	return true;
}

bool ULeeGameplayAbility::ChangeActivationGroup(ELeeAbilityActivationGroup NewGroup)
{
	ENSURE_ABILITY_IS_INSTANTIATED_OR_RETURN(ChangeActivationGroup, false);

	if (!CanChangeActivationGroup(NewGroup))
	{
		return false;
	}

	if (ActivationGroup != NewGroup)
	{
		ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponentFromActorInfo();
		check(LeeASC);

		LeeASC->RemoveAbilityFromActivationGroup(ActivationGroup, this);
		LeeASC->AddAbilityToActivationGroup(NewGroup, this);

		ActivationGroup = NewGroup;
	}

	return true;
}

// 26.11.17 추가 - [로컬] 입력 액션에 매핑된 키 중 하나라도 지금 눌려 있는지 (트리거 종류와 무관한 실제 키 상태)
bool ULeeGameplayAbility::IsInputActionHeld(const UInputAction* InputAction) const
{
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	APlayerController* PC = Info ? Info->PlayerController.Get() : nullptr;
	if (!InputAction || !PC || !PC->IsLocalController())
	{
		return false;
	}

	const UEnhancedInputLocalPlayerSubsystem* InputSubsystem =
		ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer());
	if (!InputSubsystem)
	{
		return false;
	}

	for (const FKey& Key : InputSubsystem->QueryKeysMappedToAction(InputAction))
	{
		if (PC->IsInputKeyDown(Key))
		{
			return true;
		}
	}
	return false;
}

bool ULeeGameplayAbility::CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                    FGameplayTagContainer* OptionalRelevantTags) const
{
	 if(!Super::CheckCost(Handle, ActorInfo, OptionalRelevantTags))
	 {
		return false;		 
	 }
	for (TObjectPtr<ULeeAbilityCost> AdditionalCost : AdditionalCosts)
	{
		if (AdditionalCost != nullptr)
		{
			if (!AdditionalCost->CheckCost(this, Handle, ActorInfo, OptionalRelevantTags))
			{
				return false;
			}
		}
	}
	return true;
	 	
}

void ULeeGameplayAbility::ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	Super::ApplyCost(Handle, ActorInfo, ActivationInfo);
	check(ActorInfo);

	for (TObjectPtr<ULeeAbilityCost> AdditionalCost : AdditionalCosts)
	{
		if (AdditionalCost != nullptr)
		{
			AdditionalCost->ApplyCost(this, Handle, ActorInfo, ActivationInfo);;
		}
	}
}

void ULeeGameplayAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	// 어빌리티가 활성화될 때 ActivationGroup 카운트를 증가시킨다
	if (ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponentFromActorInfo())
	{
		LeeASC->AddAbilityToActivationGroup(ActivationGroup, this);
	}

	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

void ULeeGameplayAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	// 어빌리티가 종료될 때 ActivationGroup 카운트를 감소시킨다
	if (IsEndAbilityValid(Handle, ActorInfo))
	{
		if (ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponentFromActorInfo())
		{
			LeeASC->RemoveAbilityFromActivationGroup(ActivationGroup, this);
		}
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
