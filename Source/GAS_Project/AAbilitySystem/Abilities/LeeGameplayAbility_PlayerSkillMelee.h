// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility_PlayerAttackMelee.h"
#include "LeeGameplayAbility_PlayerSkillMelee.generated.h"

// 26.12.11 추가 - Player 근접 스킬 어빌리티. 평타 클래스의 몽타주·판정·데미지·워핑·게스트 동기화를 그대로 쓰고,
// FP 비용(AdditionalCosts의 LeeAbilityCost_FP)과 스킬 데이터 검사만 더한다.
// AttackDataList[0] 하나만 쓴다 (콤보·차지·대시는 BP에서 비워 둔다). 단독 발동과 평타 연계 발동이 같은 검사를 거친다.
UCLASS()
class GAS_PROJECT_API ULeeGameplayAbility_PlayerSkillMelee : public ULeeGameplayAbility_PlayerAttackMelee
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_PlayerSkillMelee(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 부모 검사(태그·FP·쿨다운) + 스킬 데이터 검사. 평타 연계의 사전 검사도 이 함수를 쓴다 */
	virtual bool CanActivateIgnoringActivationGroup(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr, OUT FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	/** 스킬 → 스킬 연계는 이번 범위가 아니므로 스킬 중의 스킬 입력은 받지 않는다 */
	virtual bool TryConsumeLinkInput(const FGameplayTag& InputTag) override { return false; }

protected:
	/** 첫 호출 때 한 번만 FP 비용을 커밋한 뒤 부모 재생 (부모 공격 GA는 시작 때 쿨다운만 커밋하므로) */
	virtual void PlayAttackMontage(UAnimMontage* Montage, FName StartSection) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	/** 스킬 몽타주가 지정돼 있는지 (AttackDataList[0].Montage) */
	bool IsSkillDataValid() const;

	/** 이번 활성화에서 FP 비용을 이미 커밋했는지 */
	bool bSkillCostCommitted = false;
};
