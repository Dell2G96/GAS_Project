// 26.12.02 신규 - 공용 적 StateTree 노드: 공격 선택·수행, 대기, 어빌리티 보유 조건

#pragma once

#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "Tasks/StateTreeAITask.h"
#include "GameplayTagContainer.h"
#include "GameplayAbilitySpecHandle.h"
#include "GAS_Project/AAI/Token/LeeAttackTokenComponent.h"
#include "LeeStateTreeNodes_Combat.generated.h"

class AAIController;
class ULeeAbilityEndListener;

// ---------------------------------------------------------------------------
// Lee Can Select Attack
// ---------------------------------------------------------------------------

/** FLeeStateTreeCondition_CanSelectAttack 데이터 */
USTRUCT()
struct FLeeCanSelectAttackInstanceData
{
	GENERATED_BODY()

	/** 자기 자신 (Context Actor) */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** 평가기 TargetActor */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor = nullptr;

	/** 평가기 AttackTokenComponent (타깃에 없으면 비어 있어도 된다) */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<ULeeAttackTokenComponent> TokenComponent = nullptr;

	/** true면 끼어드는 공격(반격·근접 우선)만 본다 — 대기·이동 중 끊고 들어가는 전이용 */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bInterruptOnly = false;
};

/** 컨트롤러 CombatData의 공격 목록 중 지금 쓸 수 있는 공격이 하나라도 있는가 */
USTRUCT(meta = (DisplayName = "Lee Can Select Attack", Category = "Lee|AI|Condition"))
struct GAS_PROJECT_API FLeeStateTreeCondition_CanSelectAttack : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeeCanSelectAttackInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

// ---------------------------------------------------------------------------
// Lee Self Has Ability
// ---------------------------------------------------------------------------

/** FLeeStateTreeCondition_SelfHasAbility 데이터 */
USTRUCT()
struct FLeeSelfHasAbilityInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** 가지고 있는지 볼 어빌리티 태그 (예: Souls.Abilities.Guard, Souls.Abilities.MagicShield) */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	FGameplayTag AbilityTag;
};

/** 내 ASC에 AbilityTag를 가진 어빌리티가 있는가 — 같은 트리에서 방패 적과 쉴드 적을 나누는 데 쓴다 */
USTRUCT(meta = (DisplayName = "Lee Self Has Ability", Category = "Lee|AI|Condition"))
struct GAS_PROJECT_API FLeeStateTreeCondition_SelfHasAbility : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeeSelfHasAbilityInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

// ---------------------------------------------------------------------------
// Lee Perform Attack
// ---------------------------------------------------------------------------

/** FLeeStateTreeTask_PerformAttack 데이터 */
USTRUCT()
struct FLeePerformAttackInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** 평가기 TargetActor */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> TargetActor = nullptr;

	/** 평가기 AttackTokenComponent (타깃에 없으면 비어 있어도 된다) */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<ULeeAttackTokenComponent> TokenComponent = nullptr;

	/** 26.12.02 추가 - true면 끼어드는 공격(반격·근접 우선)만 고른다 — 대기·후딜을 끊고 들어오는 상태용 */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bInterruptOnly = false;

	/** 조준이 필요한 공격: 이 각도(도) 안으로 돌면 어빌리티를 켠다 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float FaceToleranceDeg = 15.f;

	/** 조준이 이 시간(초) 안에 끝나지 않아도 그냥 켠다 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float FaceTimeoutSeconds = 1.f;

	/** 어빌리티가 이 시간 안에 끝나지 않으면 실패 처리 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float TimeoutSeconds = 8.f;

	// --- 런타임 ---
	UPROPERTY()
	int32 AttackIndex = INDEX_NONE;

	UPROPERTY()
	FGameplayTag AbilityTag;

	UPROPERTY()
	FLeeAttackClaimHandle TokenHandle;

	UPROPERTY()
	FGameplayAbilitySpecHandle ActivatedSpecHandle;

	UPROPERTY()
	TObjectPtr<ULeeAbilityEndListener> EndListener = nullptr;

	UPROPERTY()
	bool bActivated = false;

	UPROPERTY()
	float ElapsedSeconds = 0.f;
};

/**
 * 공격 1회를 끝까지 담당한다: 공격 목록에서 고르기 → 토큰 예약 → (필요하면 조준) → 어빌리티 실행 → 끝날 때까지 대기.
 * 고른 공격의 후딜 시간을 프로필 컴포넌트에 남겨 Lee Combat Wait(후딜 모드)가 쓰게 한다.
 * 상태를 떠날 때 토큰은 항상 반납하고, 아직 실행 중인 어빌리티는 취소한다.
 */
USTRUCT(meta = (DisplayName = "Lee Perform Attack", Category = "Lee|AI|Action"))
struct GAS_PROJECT_API FLeeStateTreeTask_PerformAttack : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeePerformAttackInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	FLeeStateTreeTask_PerformAttack();

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	/** 고른 공격의 어빌리티를 켠다 */
	EStateTreeRunStatus ActivateSelectedAbility(FStateTreeExecutionContext& Context, FInstanceDataType& Data) const;
};

// ---------------------------------------------------------------------------
// Lee Combat Wait
// ---------------------------------------------------------------------------

/** FLeeStateTreeTask_CombatWait 데이터 */
USTRUCT()
struct FLeeCombatWaitInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** 바라볼 대상 (평가기 TargetActor, 비어 있으면 바라보지 않음) */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<AActor> TargetActor = nullptr;

	/** 대기 시간(초) 최소·최대 — 평가기 출력에 바인딩한다 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float MinSeconds = 1.f;

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float MaxSeconds = 2.f;

	/** true면 직전 공격이 남긴 후딜 시간을 쓴다 (없으면 Min~Max) */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bUseAttackRecover = false;

	/** 평가기 DistanceTier — bEndOnTierChange일 때 바인딩한다 */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	int32 DistanceTier = 0;

	/** true면 거리 구간이 바뀌는 순간 대기를 끝낸다 (타깃이 멀어지면 다시 판단) */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bEndOnTierChange = false;

	// --- 런타임 ---
	UPROPERTY()
	float ElapsedSeconds = 0.f;

	UPROPERTY()
	float DurationSeconds = 0.f;

	UPROPERTY()
	int32 StartTier = 0;
};

/** 정해진 시간 동안 타깃을 바라보며 제자리에서 기다린다 (공격 후딜·대기·순찰 대기 공용) */
USTRUCT(meta = (DisplayName = "Lee Combat Wait", Category = "Lee|AI|Action"))
struct GAS_PROJECT_API FLeeStateTreeTask_CombatWait : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeeCombatWaitInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	FLeeStateTreeTask_CombatWait();

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
