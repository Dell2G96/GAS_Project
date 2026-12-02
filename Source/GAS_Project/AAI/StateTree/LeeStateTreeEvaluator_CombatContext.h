// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeEvaluatorBase.h"
#include "GAS_Project/AAI/StateTree/LeeGuardThreat.h"
#include "LeeStateTreeEvaluator_CombatContext.generated.h"

class AAIController;
class UEnvQuery;
class ULeeAttackTokenComponent;
class ULeeAttackerProfileComponent;
class ULeeEnemyCombatData;

/**
 * FLeeStateTreeEvaluator_CombatContext의 StateTree 에디터 노출 데이터.
 * Input은 Context(AIController/Actor)에 바인딩하고, Output은 각 State의 Enter Condition·
 * Consideration·Task 파라미터가 읽어간다. 타겟 판단 자체는 하지 않고
 * ULeeTargetSelectionComponent가 낸 결론을 그대로 옮긴다.
 */
USTRUCT()
struct FLeeCombatContextInstanceData
{
	GENERATED_BODY()

	// --- Input (Context 바인딩) ---
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AAIController> AIController = nullptr;

	/** controlled Pawn (StateTree 에디터에서 Context Actor에 바인딩) */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	// --- Parameter ---
	/** true면 Z축을 무시하고 수평 거리만 계산 (소울라이크 지형 기본) */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bUse2DDistance = true;

	/** TODO: 튜닝 필요 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float CloseEnterDistance = 300.f;

	/** TODO: 튜닝 필요 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float CloseExitDistance = 350.f;

	/** TODO: 튜닝 필요 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float FarEnterDistance = 900.f;

	/** TODO: 튜닝 필요 */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float FarExitDistance = 800.f;

	// --- 26.11.08 추가 - 반응 가드 (0이면 감지하지 않음, 트리 자동 생성 설정이 넣는다) ---
	/** 플레이어 공격 판정 구간 1회당 가드(또는 쉴드)할 확률 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Guard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float GuardChance = 0.f;

	/** 가드하기로 했을 때 그중 퍼펙트 가드를 노릴 확률 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Guard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PerfectGuardChance = 0.f;

	/** 판정 시작 몇 초 전에 가드를 올릴지 — GA_Guard의 PerfectGuardWindow보다 작아야 퍼펙트가 성립한다 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Guard", meta = (ClampMin = "0.0"))
	float PerfectGuardLeadTime = 0.1f;

	// --- 26.12.01 추가 - 회피 (HitReact 상태의 Dodge 자식). 가드:회피 선택 비율 = GuardChance:DodgeChance ---
	/** 플레이어 공격 판정 구간 1회당 기본 회피 확률 (GuardChance와 더한 값이 기본 반응 확률) */
	UPROPERTY(EditAnywhere, Category = "Parameter|Dodge", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DodgeChance = 0.f;

	/** 회피하기로 했을 때 그중 퍼펙트 회피를 노릴 확률 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Dodge", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PerfectDodgeChance = 0.f;

	/** 일반 회피: 판정 시작 몇 초 전에 회피를 시작할지 — 회피 무적 구간 안, 퍼펙트 구간 밖에 맞도록 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Dodge", meta = (ClampMin = "0.0"))
	float DodgeLeadTime = 0.35f;

	/** 퍼펙트 회피: 판정 시작 몇 초 전에 회피를 시작할지 — 회피 어빌리티의 퍼펙트 구간 안에 맞도록 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Dodge", meta = (ClampMin = "0.0"))
	float PerfectDodgeLeadTime = 0.1f;

	// --- 26.12.01 추가 - 연속 공격 시 반응 확률 상승 ---
	/** 반응(가드·회피)하지 못한 판정 구간마다 반응 확률에 곱할 계수 (1이면 상승 없음) */
	UPROPERTY(EditAnywhere, Category = "Parameter|Escalation", meta = (ClampMin = "1.0"))
	float MissChanceMultiplier = 1.f;

	/** 상승한 반응 확률의 상한 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Escalation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxReactChance = 1.f;

	/** 플레이어 공격이 이 시간(초) 동안 없으면 상승한 확률을 처음으로 되돌린다 */
	UPROPERTY(EditAnywhere, Category = "Parameter|Escalation", meta = (ClampMin = "0.0"))
	float MissResetTime = 2.f;

	// --- 26.12.02 추가 - 경직 탈출 ---
	/** 경직 중 최소 몇 타를 맞은 뒤부터 반응 추첨을 할지 (경직마다 Min~Max에서 무작위) */
	UPROPERTY(EditAnywhere, Category = "Parameter|HitReactEscape", meta = (ClampMin = "1"))
	int32 HitReactEscapeMinHits = 1;

	/** 경직 탈출 타수 최대값. 0이면 경직 탈출 없음 (경직 중에는 추첨하지 않음) */
	UPROPERTY(EditAnywhere, Category = "Parameter|HitReactEscape", meta = (ClampMin = "0"))
	int32 HitReactEscapeMaxHits = 0;

	// --- Output ---
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> TargetActor = nullptr;

	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<ULeeAttackTokenComponent> AttackTokenComponent = nullptr;

	/** 자신(Enemy Pawn)의 공격 프로필 — Linked Asset 파라미터가 예: AttackerProfileComponent.LightAttack 처럼 프로퍼티 경로로 바로 참조할 수 있도록 출력한다 */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<ULeeAttackerProfileComponent> AttackerProfileComponent = nullptr;

	/** 캡슐 반경 보정을 뺀 표면-표면 거리 (cm), 0 미만은 0으로 클램프 */
	UPROPERTY(EditAnywhere, Category = "Output")
	float DistanceToTarget = 0.f;

	/** 자신의 정면 기준 타겟 방향까지의 각도 (도, -180~180) */
	UPROPERTY(EditAnywhere, Category = "Output")
	float AngleToTarget = 0.f;

	/** 타겟이 전방 반구(±90도) 안에 있는가 */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsTargetInFront = false;

	UPROPERTY(EditAnywhere, Category = "Output")
	float SelfStaminaRatio = 1.f;

	UPROPERTY(EditAnywhere, Category = "Output")
	float SelfHealthRatio = 1.f;

	// 히스테리시스 적용된 거리 티어 플래그 (P0-6) — 서로 배타적
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsCloseTier = false;

	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsMidTier = false;

	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsFarTier = false;

	/** 디버그/애니용 참고 값 — 현재 어택 토큰을 하나도 Claim할 수 없는 상태인지 (StateTree 판정에는 쓰지 않는다, P0-3) */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsAttackSuppressed = false;

	/** 26.11.08 추가 - 플레이어 근접 공격의 판정 구간이 진행 중이거나 다가오는 중 */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bGuardThreatActive = false;

	/** 26.11.08 추가 - 지금 가드(또는 쉴드)를 올려야 함 */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bShouldGuardNow = false;

	/** 26.11.08 추가 - 이번 틱에 퍼펙트 판정 시간을 다시 열어야 함.
	 *  26.11.25 - 참이고 가드 중이면 평가기가 직접 Event_Guard_RefreshPerfectWindow를 보낸다 (모든 가드 태스크 공통) */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bShouldRefreshPerfect = false;

	/** 26.12.01 추가 - 지금 회피를 시작해야 함 (일반·퍼펙트 리드 타임 도달) */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bShouldDodgeNow = false;

	/** 26.12.01 추가 - 지금 적용 중인 반응 확률 (연속 공격 계수 반영, 디버그용) */
	UPROPERTY(EditAnywhere, Category = "Output")
	float CurrentReactChance = 0.f;

	// --- 26.12.02 추가 - 공용 트리용 출력. 컨트롤러의 CombatData(ULeeEnemyCombatData) 값을 그대로 옮긴다 ---
	/** 타깃이 있는가 (Combat 상태 진입 조건) */
	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	bool bHasTarget = false;

	/** 거리 구간 번호 (0=가까움, 1=중간, 2=멂) — 대기 태스크가 구간 변화를 감지할 때 쓴다 */
	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	int32 DistanceTier = 1;

	/** 스태미나가 물러날 기준 아래인가 / 물러난 뒤 회복했는가 */
	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	bool bShouldRetreat = false;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	bool bRetreatRecovered = true;

	/** 물러날 스태미나 기준 / 회복 기준 (0이면 물러나지 않음) */
	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float RetreatStaminaRatio = 0.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float RetreatRecoverStaminaRatio = 0.5f;

	/** 접근 대신 재배치를 쓰는 적인가 (RepositionQuery 지정) / 접근하는 적인가 */
	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	bool bUseReposition = false;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	bool bUseApproach = true;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float WalkSpeed = 200.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float RunSpeed = 450.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	TObjectPtr<UEnvQuery> ApproachQuery = nullptr;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float ApproachRequeryInterval = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float ApproachGuardChance = 0.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	TObjectPtr<UEnvQuery> RepositionQuery = nullptr;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float RepositionMaxSeconds = 4.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float StrafeRadius = 350.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float StrafeMinSeconds = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float StrafeMaxSeconds = 4.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float StrafeDirectionChangeInterval = 3.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float StrafeGuardChance = 0.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float HoldMinSeconds = 2.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float HoldMaxSeconds = 3.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float HoldGuardChance = 0.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float RetreatRadius = 500.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float ShieldStrafeRadius = 900.f;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	FName PatrolTag;

	UPROPERTY(EditAnywhere, Category = "Output|Shared")
	float PatrolWaitSeconds = 5.f;

	// --- 26.12.03 추가 - 엄폐·옆걸음 (데이터 bUseCover / SidestepChance로 켠 몹만) ---
	/** 엄폐 행동을 쓰는 몹인가 (bUseCover && CoverQuery) */
	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	bool bUseCover = false;

	/** 지금 타깃이 나를 조준하고 있거나(활 조준 + 원뿔 + 시야) 타깃 화살이 나에게 날아오는 중 */
	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	bool bAimedAtByTarget = false;

	/** 지금 엄폐하러 가야 함 (조준 감지 + 반응 시간 + 확률 + 쿨다운 통과) */
	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	bool bShouldTakeCover = false;

	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	TObjectPtr<UEnvQuery> CoverQuery = nullptr;

	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	TObjectPtr<UEnvQuery> PeekQuery = nullptr;

	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	float HideMinSeconds = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	float HideMaxSeconds = 1.0f;

	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	float MaxHideSeconds = 4.f;

	/** 공격 뒤 옆걸음을 쓰는 몹인가 / 옆걸음 확률 (Random 조건 Threshold에 바인딩) */
	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	bool bUseSidestep = false;

	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	float SidestepChance = 0.f;

	/** 두 캐릭터 중심 사이 수평 거리(cm) — 옆걸음이 지금 거리 그대로 돌도록 반경에 바인딩 */
	UPROPERTY(EditAnywhere, Category = "Output|Cover")
	float CenterDistanceToTarget = 0.f;

	// --- 내부 상태 ---
	/** 26.12.03 추가 - 엄폐 판단 기억: 조준을 처음 알아챈 시각, 이번 기회의 반응 시간·추첨 결과, 마지막으로 엄폐 중이던 시각 */
	double AimNoticedTime = -1.0;
	float CoverReactionDelay = 0.f;
	bool bCoverRolled = false;
	bool bCoverAccepted = false;
	bool bAimByArrow = false;
	double LastInCoverTime = -1000.0;
	/** 타겟 변경 감지용 — 바뀐 프레임에만 AttackTokenComponent를 재해석한다 */
	UPROPERTY()
	TWeakObjectPtr<AActor> CachedTargetForTokenLookup;

	/** 거리 티어 이력 (0=Close, 1=Mid, 2=Far) — 히스테리시스 상태 머신의 현재 상태 */
	UPROPERTY()
	uint8 CurrentTier = 1;

	/** 26.11.08 추가 - 플레이어 공격 감지 기억 (구간마다 확률 1회) */
	UPROPERTY()
	FLeeGuardThreatState GuardThreat;
};

/**
 * Enemy StateTree Root에 배치하는 전투 컨텍스트 Evaluator.
 * ULeeTargetSelectionComponent(타겟)·ULeeThreatComponent·ULeeSoulsStatSet(스태미나/체력)의
 * 결론을 매 프레임 모아 StateTree가 바로 읽을 수 있는 거리/각도/티어 값으로 가공한다.
 * 판단은 하지 않는다 — 타겟 선정은 ULeeTargetSelectionComponent, 토큰 가부는
 * ULeeAttackTokenComponent가 전담하고, 이 Evaluator는 그 결과를 옮기고 파생값만 계산한다.
 */
USTRUCT(meta = (DisplayName = "Lee Combat Context", Category = "Lee|AI|Evaluator"))
struct GAS_PROJECT_API FLeeStateTreeEvaluator_CombatContext : public FStateTreeEvaluatorCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FLeeCombatContextInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual void Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;

	/** 26.11.08 추가 - 트리 시작 시 PerfectGuardLeadTime이 GA_Guard의 퍼펙트 판정 시간보다 짧은지 검사 */
	virtual void TreeStart(FStateTreeExecutionContext& Context) const override;

private:
	/** 26.12.02 추가 - 컨트롤러의 CombatData가 있으면 파라미터를 덮어쓰고 공용 트리용 출력을 채운다 */
	static void ApplyCombatData(FInstanceDataType& Data, const ULeeEnemyCombatData* CombatData);

	/** 26.12.03 추가 - 타깃이 나를 조준 중인가 (활 조준 태그 + 조준 방향 원뿔 + 시야) 또는 타깃 화살이 나에게 날아오는가 */
	static bool IsAimedAtByTarget(const AActor* Self, const AActor* Target, float AimConeDeg, bool& bOutByArrow);

	/** 26.12.03 추가 - 조준 감지 결과로 엄폐 여부를 정한다 (반응 시간·확률·쿨다운, 엄폐 중이면 쿨다운 기준 시각 갱신) */
	static void UpdateCoverDecision(FInstanceDataType& Data, const ULeeEnemyCombatData* CombatData, const class UAbilitySystemComponent* OwnerASC, double Now);
};
