// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "LeeAbilityCost.h"
#include "LeeAbilityCost_FP.generated.h"

class UGameplayEffect;

// 26.12.11 추가 - 스킬 GA의 FP 비용 (AdditionalCosts에 꽂아 쓴다).
// FP가 Cost보다 적으면 발동하지 않고, 발동하면 서버에서 CostEffect로 FP를 Cost만큼 뺀다.
UCLASS(meta = (DisplayName = "FP"))
class GAS_PROJECT_API ULeeAbilityCost_FP : public ULeeAbilityCost
{
	GENERATED_BODY()

public:
	virtual bool CheckCost(const class ULeeGameplayAbility* Ability, const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ApplyCost(const ULeeGameplayAbility* Ability, const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) override;

	/** 비용 값 (슬롯 HUD도 이 값을 읽어 표시와 실제 검사가 같게 한다) */
	float GetCost() const { return Cost; }

protected:
	/** 스킬 1회에 쓰는 FP 점수 (10점 = 구슬 1칸) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Costs, meta = (ClampMin = "0.0"))
	float Cost = 10.0f;

	/** FP를 SetByCaller(Souls.SetByCaller.FP)만큼 더하는 즉시 GE (GE_FP_Change). 비어 있으면 발동하지 않는다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Costs)
	TSubclassOf<UGameplayEffect> CostEffect;
};
