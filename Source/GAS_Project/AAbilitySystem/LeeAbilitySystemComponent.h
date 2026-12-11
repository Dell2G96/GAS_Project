// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "Abilities/LeeGameplayAbility.h"
#include "LeeAbilitySystemComponent.generated.h"


UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class GAS_PROJECT_API ULeeAbilitySystemComponent : public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	ULeeAbilitySystemComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	
	//~UActorComponent interface
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~End of UActorComponent interface

	virtual void InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor) override;

	bool IsActivationGroupBlocked(ELeeAbilityActivationGroup Group) const;

	/** 26.11.11 추가 - Exclusive 어빌리티(공격·피격 리액션·처형 등)가 하나라도 실행 중인지 */
	bool HasActiveExclusiveAbility() const;
	void AddAbilityToActivationGroup(ELeeAbilityActivationGroup Group, ULeeGameplayAbility* LeeAbility);

	void CancelActivationGroupAbilities(ELeeAbilityActivationGroup Group, ULeeGameplayAbility* IgnoreAbility, bool bReplicateCancelAbility);

	typedef TFunctionRef<bool(const ULeeGameplayAbility* LyraAbility, FGameplayAbilitySpecHandle Handle)> TShouldCancelAbilityFunc;
	void CancelAbilitiesByFunc(TShouldCancelAbilityFunc ShouldCancelFunc, bool bReplicateCancelAbility);	
	
	void AbilityInputTagPressed(const FGameplayTag& InputTag);
	void AbilityInputTagReleased(const FGameplayTag& InputTag);
	void ProcessAbilityInput(float DeltaTime, bool bGamePaused);

	void RemoveAbilityFromActivationGroup(ELeeAbilityActivationGroup Group, ULeeGameplayAbility* LeeAbility);

	void TryActivateAbilitiesOnSpawn();
	
protected:
	virtual void AbilitySpecInputPressed(FGameplayAbilitySpec& Spec) override;
	virtual void AbilitySpecInputReleased(FGameplayAbilitySpec& Spec) override;

	/** 26.12.11 추가 - 스킬 입력을 실행 중인 어빌리티(평타)에 먼저 넘긴다. 하나라도 받으면(연계 예약) true */
	bool TryRouteSkillInputToActiveAbility(const FGameplayTag& InputTag);

protected:

	TArray<FGameplayAbilitySpecHandle> InputPressedSpecHandles;
	
	TArray<FGameplayAbilitySpecHandle> InputReleasedSpecHandles;
	
	TArray<FGameplayAbilitySpecHandle> InputHeldSpecHandles;

	int32 ActivationGroupCounts[(uint8)ELeeAbilityActivationGroup::MAX];
	
};

