// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeGameplayAbility_PlayerSkillMelee.h"

#include "Animation/AnimMontage.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"

// 스킬 식별 태그를 붙인다 (네트워크 정책·활성화 그룹 Exclusive_Blocking은 부모 그대로)
ULeeGameplayAbility_PlayerSkillMelee::ULeeGameplayAbility_PlayerSkillMelee(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 부모가 넣은 태그(Status.Attack.Melee)에 스킬 태그를 더한다 (AbilityTags 직접 수정은 5.5부터 비권장이라 SetAssetTags 사용)
	FGameplayTagContainer SkillAssetTags = GetAssetTags();
	SkillAssetTags.AddTag(MyTags::Souls::Ability_Skill);
	SetAssetTags(SkillAssetTags);
}

// 부모의 발동 검사(태그·FP 비용·쿨다운)에 스킬 데이터 검사를 더한다.
// 몽타주가 비어 있으면 발동 함수 안에서 바로 끝나므로, 평타를 끊기 전에 여기서 미리 거른다
bool ULeeGameplayAbility_PlayerSkillMelee::CanActivateIgnoringActivationGroup(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!IsSkillDataValid())
	{
		UE_LOG(LogLee, Warning, TEXT("[Skill] %s: AttackDataList[0].Montage가 비어 있어 발동하지 않음"), *GetName());
		return false;
	}

	return Super::CanActivateIgnoringActivationGroup(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

// 첫 몽타주 재생 직전에 한 번만 FP 비용을 커밋한다. 실패하면(서버와 FP가 어긋남 등) 스킬을 끝낸다.
// ActivateAbility 맨 앞이 아니라 여기서 하는 이유: 부모 ActivateAbility 안에서 활성화 그룹 등록이 끝난 뒤라 EndAbility를 불러도 그룹 카운트가 맞는다
void ULeeGameplayAbility_PlayerSkillMelee::PlayAttackMontage(UAnimMontage* Montage, FName StartSection)
{
	if (!bSkillCostCommitted)
	{
		bSkillCostCommitted = true;
		if (!CommitAbilityCost(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo))
		{
			UE_LOG(LogLee, Warning, TEXT("[Skill] %s: FP 비용 커밋 실패 — 스킬 종료"), *GetName());
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility*/true, /*bWasCancelled*/true);
			return;
		}
	}

	Super::PlayAttackMontage(Montage, StartSection);
}

// 비용 커밋 표시를 지우고 부모 종료 처리
void ULeeGameplayAbility_PlayerSkillMelee::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	bSkillCostCommitted = false;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

// 스킬 몽타주가 지정돼 있는지 (스킬은 AttackDataList[0] 하나만 쓴다)
bool ULeeGameplayAbility_PlayerSkillMelee::IsSkillDataValid() const
{
	return AttackDataList.IsValidIndex(0) && AttackDataList[0].Montage != nullptr;
}
