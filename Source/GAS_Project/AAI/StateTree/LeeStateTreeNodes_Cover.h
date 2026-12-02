// 26.12.03 신규 - 원거리 AI 엄폐용 StateTree 노드: 숨어서 기다리기, 상태 동안 태그 붙이기

#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "GameplayTagContainer.h"
#include "LeeStateTreeNodes_Cover.generated.h"

// ---------------------------------------------------------------------------
// Lee Hide In Cover
// ---------------------------------------------------------------------------

/** FLeeStateTreeTask_HideInCover 데이터 */
USTRUCT()
struct FLeeHideInCoverInstanceData
{
	GENERATED_BODY()

	/** 평가기 bAimedAtByTarget — 참인 동안은 계속 숨는다 */
	UPROPERTY(EditAnywhere, Category = "Input")
	bool bAimedAtByTarget = false;

	/** 조준이 풀린 뒤 기다리는 시간(초) 최소·최대 */
	UPROPERTY(EditAnywhere, Category = "Input")
	float HideMinSeconds = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Input")
	float HideMaxSeconds = 1.0f;

	/** 조준이 계속돼도 이 시간(초)이 지나면 끝낸다 */
	UPROPERTY(EditAnywhere, Category = "Input")
	float MaxHideSeconds = 4.f;

	// --- 런타임 ---
	float ElapsedSeconds = 0.f;
	float ClearSeconds = 0.f;
	float ClearTargetSeconds = 0.f;
};

/**
 * 엄폐 지점에서 숨어 기다린다.
 * 조준이 풀린 뒤 HideMin~Max(무작위)초가 지나거나, MaxHideSeconds가 지나면 성공으로 끝난다 (→ 엿보기).
 */
USTRUCT(meta = (DisplayName = "Lee Hide In Cover", Category = "Lee|AI|Cover"))
struct GAS_PROJECT_API FLeeStateTreeTask_HideInCover : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeeHideInCoverInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

// ---------------------------------------------------------------------------
// Lee Add Loose Tag While Active
// ---------------------------------------------------------------------------

/** FLeeStateTreeTask_AddLooseTagWhileActive 데이터 */
USTRUCT()
struct FLeeAddLooseTagInstanceData
{
	GENERATED_BODY()

	/** 자기 자신 (Context Actor) */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** 상태가 켜져 있는 동안 붙일 태그 */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	FGameplayTag Tag;
};

/**
 * 상태가 켜져 있는 동안 자기 ASC에 루즈 태그를 붙이고, 나갈 때 뗀다 (서버 전용, 복제 안 함).
 * 스스로 끝나지 않으므로 부모 상태에 두고 bConsideredForCompletion을 끈다.
 */
USTRUCT(meta = (DisplayName = "Lee Add Loose Tag While Active", Category = "Lee|AI|Cover"))
struct GAS_PROJECT_API FLeeStateTreeTask_AddLooseTagWhileActive : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeeAddLooseTagInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	FLeeStateTreeTask_AddLooseTagWhileActive();

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
