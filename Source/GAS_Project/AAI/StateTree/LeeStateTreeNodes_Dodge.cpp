// 26.12.01 신규 - Enemy 공용 반응 회피 StateTree 노드 (HitReact 상태의 Dodge 자식)

#include "LeeStateTreeNodes_Dodge.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "StateTreeExecutionContext.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"

// 감지 결과 + 공격·피격·그로기·회피 중 아님 + 스태미나 > 0
bool FLeeStateTreeCondition_CanReactWithDodge::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.bShouldDodgeNow)
	{
		return false;
	}

	const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor);
	return ASC
		&& !ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Attack_Attacking)
		&& !ASC->HasMatchingGameplayTag(MyTags::Souls::Status_HitReact)
		&& !ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy)
		&& !ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Dodge_Active)
		&& ASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()) > 0.f;
}
