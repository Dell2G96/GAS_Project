// 26.12.01 신규 - Enemy 공용 반응 회피 StateTree 노드 (HitReact 상태의 Dodge 자식)

#pragma once

#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "LeeStateTreeNodes_Dodge.generated.h"

/** FLeeStateTreeCondition_CanReactWithDodge 데이터 — 평가기(Lee Combat Context) 출력에 바인딩한다 */
USTRUCT()
struct FLeeCanReactWithDodgeInstanceData
{
	GENERATED_BODY()

	/** 자기 자신 (Context Actor 바인딩) */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** 평가기 bShouldDodgeNow */
	UPROPERTY(EditAnywhere, Category = "Input")
	bool bShouldDodgeNow = false;
};

/**
 * 지금 플레이어 공격을 회피할 수 있는지 판단한다.
 * 감지 결과(bShouldDodgeNow) + 공격·피격·그로기·회피 중 아님 + 스태미나 > 0
 */
USTRUCT(meta = (DisplayName = "Lee Can React With Dodge", Category = "Lee|AI|Condition"))
struct GAS_PROJECT_API FLeeStateTreeCondition_CanReactWithDodge : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeeCanReactWithDodgeInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
