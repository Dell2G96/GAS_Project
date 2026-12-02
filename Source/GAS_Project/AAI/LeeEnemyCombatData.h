// 26.12.02 신규 - 적 1종의 전투 값·공격 목록을 모은 데이터 에셋 (공용 StateTree가 읽는다)

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "GAS_Project/AAI/Token/LeeAttackTokenComponent.h"
#include "LeeEnemyCombatData.generated.h"

class UEnvQuery;

/**
 * 공격 1종의 사용 조건 — AI가 "지금 이 공격을 써도 되는가"를 판단하는 데이터.
 * 거리는 어빌리티의 MaxStartDistance와 같은 기준(두 캐릭터 중심 사이의 수평 거리, cm)이다.
 */
USTRUCT(BlueprintType)
struct FLeeEnemyAttackEntry
{
	GENERATED_BODY()

	/** 로그에 찍을 이름 (예: "단타", "반격") */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	FName DebugName;

	/** 실행할 어빌리티 태그 — ASC의 어빌리티 중 이 태그를 정확히 가진 것 1개를 켠다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	FGameplayTag AbilityTag;

	/** 동시 공격 토큰 (QuotaTag가 비어 있으면 토큰 없이 공격) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Token")
	FLeeAttackReservationConfig Token;

	/** true면 인원 제한을 무시하고 토큰을 받는다 (바짝 붙은 적의 즉시 공격) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Token")
	bool bPriorityToken = false;

	/**
	 * true면 대기·이동·후딜 중에도 끼어들어 바로 쓴다 (반격·근접 우선 공격).
	 * 끼어드는 공격 중 RequiredSelfTag가 있는 것(반격)은 후보에 있으면 그것만 고르고,
	 * 나머지(근접 우선)는 일반 선택에서 다른 공격과 가중치로 경쟁한다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition")
	bool bInterrupts = false;

	/** 이 거리(cm) 이상일 때만 후보 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition", meta = (ClampMin = "0.0"))
	float MinDistance = 0.f;

	/** 이 거리(cm) 이하일 때만 후보 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition", meta = (ClampMin = "0.0"))
	float MaxDistance = 300.f;

	/** 정면 기준 이 각도(도) 안에 타깃이 있을 때만 후보 (180이면 제한 없음) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float MaxAngleDeg = 180.f;

	/** 내 스태미나 비율이 이 값 이상일 때만 후보 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinSelfStaminaRatio = 0.f;

	/** 내 체력 비율이 이 범위 안일 때만 후보 (페이즈·궁지 공격용) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinSelfHealthRatio = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxSelfHealthRatio = 1.f;

	/** 나에게 이 태그가 있을 때만 후보 (예: Souls.Status.CounterWindow → 반격 전용) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition")
	FGameplayTag RequiredSelfTag;

	/** 타깃에게 이 태그가 있을 때만 후보 (예: 회복 중 응징) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition")
	FGameplayTag RequiredTargetTag;

	/** AI가 같은 공격을 다시 쓰기까지 최소 간격(초). 어빌리티 쿨다운과 별개 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition", meta = (ClampMin = "0.0"))
	float ReuseInterval = 0.f;

	/** 재사용 간격을 함께 쓰는 묶음 태그 (비우면 AbilityTag로 따로 잰다). 같은 묶음이면 하나를 쓰면 모두 기다린다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition")
	FGameplayTag ReuseGroupTag;

	/** 기본 가중치 — 후보끼리 이 비율로 뽑는다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Weight", meta = (ClampMin = "0.0"))
	float Weight = 1.f;

	/** 타깃에게 이 태그가 있으면 가중치에 BonusWeightMultiplier를 곱한다 (예: 그로기 → 강공격) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Weight")
	FGameplayTag BonusTargetTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Weight", meta = (ClampMin = "0.0"))
	float BonusWeightMultiplier = 1.f;

	/** true면 타깃을 정면(FaceToleranceDeg 안)으로 돌린 뒤 어빌리티를 켠다 (투사체·장판처럼 조준이 필요한 공격) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Execute")
	bool bFaceTargetFirst = false;

	/** 26.12.03 추가 - true면 내 눈에서 타깃까지 시야(Visibility 트레이스)가 트였을 때만 후보 (벽 너머로 쏘지 않게 — 직선 원거리 공격) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Condition")
	bool bRequireLineOfSight = false;

	/** 이 공격이 끝난 뒤 쉬는 시간(초) 최소·최대 — 그 사이에서 무작위 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Recover", meta = (ClampMin = "0.0"))
	float RecoverMin = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack|Recover", meta = (ClampMin = "0.0"))
	float RecoverMax = 2.f;

	/** 재사용 간격을 잴 때 쓰는 태그 (묶음 태그가 있으면 그것, 없으면 어빌리티 태그) */
	FGameplayTag GetReuseKey() const { return ReuseGroupTag.IsValid() ? ReuseGroupTag : AbilityTag; }

	/** 26.12.02 추가 - 후보에 있으면 다른 공격을 제치고 혼자 뽑히는 공격인가 (끼어들기 + 내 태그 조건 = 반격) */
	bool IsExclusive() const { return bInterrupts && RequiredSelfTag.IsValid(); }
};

/**
 * 적 1종의 전투 성격을 담는 데이터 에셋. AI 컨트롤러 BP의 CombatData에 지정한다.
 * 공용 StateTree는 숫자를 직접 갖지 않고, Lee Combat Context 평가기가 이 값을 출력으로 내보낸다.
 */
UCLASS(BlueprintType)
class GAS_PROJECT_API ULeeEnemyCombatData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Pawn 또는 AI 컨트롤러에서 이 적의 전투 데이터를 찾는다 (없으면 nullptr) */
	static const ULeeEnemyCombatData* FindForActor(const AActor* PawnOrController);

	// --- 거리 구간 (캡슐 반경을 뺀 표면 거리, cm) ---
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Distance", meta = (ClampMin = "0.0"))
	float CloseEnterDistance = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Distance", meta = (ClampMin = "0.0"))
	float CloseExitDistance = 350.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Distance", meta = (ClampMin = "0.0"))
	float FarEnterDistance = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Distance", meta = (ClampMin = "0.0"))
	float FarExitDistance = 800.f;

	// --- 이동 ---
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0.0"))
	float WalkSpeed = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0.0"))
	float RunSpeed = 450.f;

	/** 접근할 지점을 고르는 EQS (플레이어 둘레 빈 지점). RepositionQuery가 있으면 접근 대신 재배치를 쓴다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement")
	TObjectPtr<UEnvQuery> ApproachQuery = nullptr;

	/** 접근 중 EQS를 다시 돌리는 주기(초) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0.0"))
	float ApproachRequeryInterval = 0.5f;

	/** 중간 거리에서 걸어서 접근할 때 가드를 들 확률 (방패 적 1, 그 외 0) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ApproachGuardChance = 0.f;

	/** 원거리 적: 가깝지 않을 때 이 EQS로 자리를 옮긴다 (비우면 접근) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement")
	TObjectPtr<UEnvQuery> RepositionQuery = nullptr;

	/** 재배치 이동 최대 시간(초) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0.1"))
	float RepositionMaxSeconds = 4.f;

	// --- 근접 대기 (공격할 수 없을 때) ---
	/** 타깃 둘레를 도는 반경(cm). 원거리 적은 크게 둬서 물러나듯 보이게 한다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0"))
	float StrafeRadius = 350.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0"))
	float StrafeMinSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0"))
	float StrafeMaxSeconds = 4.f;

	/** 도는 방향을 바꾸는 평균 주기(초). 크게 두면 한 방향으로만 돈다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.1"))
	float StrafeDirectionChangeInterval = 3.f;

	/** 도는 동안 가드를 들 확률 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StrafeGuardChance = 0.f;

	/** 제자리 대기 시간(초) 최소·최대 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0"))
	float HoldMinSeconds = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0"))
	float HoldMaxSeconds = 3.f;

	/** 제자리 대기·공격 후딜 동안 가드를 들 확률 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HoldGuardChance = 0.f;

	/** 스태미나 비율이 이 값 아래면 물러난다 (0이면 물러나지 않음) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RetreatStaminaRatio = 0.f;

	/** 물러난 뒤 이 비율 이상이 되면 다시 싸운다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RetreatRecoverStaminaRatio = 0.5f;

	/** 물러날 때 도는 반경(cm) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wait", meta = (ClampMin = "0.0"))
	float RetreatRadius = 500.f;

	// --- 방어 반응 (Lee Combat Context 평가기 파라미터를 덮어쓴다) ---
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float GuardChance = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PerfectGuardChance = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0"))
	float PerfectGuardLeadTime = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DodgeChance = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PerfectDodgeChance = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0"))
	float DodgeLeadTime = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0"))
	float PerfectDodgeLeadTime = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "1.0"))
	float MissChanceMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxReactChance = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0"))
	float MissResetTime = 2.f;

	/** 26.12.02 추가 - 경직 탈출: 경직 중 Min~Max(무작위) 타를 맞은 뒤부터 반응 추첨 → 가드·회피가 뽑히면 경직을 끊는다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "1"))
	int32 HitReactEscapeMinHits = 1;

	/** 26.12.02 추가 - 경직 탈출 타수 최대값. 0이면 경직 탈출 없음 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0"))
	int32 HitReactEscapeMaxHits = 0;

	/** 26.12.03 추가 - 시야 감지 거리(cm). 0이면 컨트롤러 AIPerception 기본값(1000)을 그대로 쓴다 (궁수처럼 멀리 보는 몹만 넣는다) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Perception", meta = (ClampMin = "0.0"))
	float SightRadius = 0.f;

	/** 26.12.03 추가 - 이 거리 밖으로 나가야 놓친다(cm). SightRadius보다 작으면 SightRadius를 쓴다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Perception", meta = (ClampMin = "0.0"))
	float LoseSightRadius = 0.f;

	/** 26.12.03 추가 - 시야에서 사라진 타깃을 기억하는 시간(초). 0이면 감지 컴포넌트 기본값(3초). 엄폐하는 몹은 숨는 동안 잊지 않게 길게 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Perception", meta = (ClampMin = "0.0"))
	float LoseSightDelay = 0.f;

	// --- 26.12.03 추가 - 엄폐 (원거리 몹: 플레이어가 조준하면 숨었다가 엿보고 쏜다) ---
	/** 엄폐 행동 사용 (CoverQuery가 있어야 동작) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover")
	bool bUseCover = false;

	/** 숨을 지점을 찾는 EQS (내 주변에서 타깃 눈에 안 보이는 지점) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover")
	TObjectPtr<UEnvQuery> CoverQuery = nullptr;

	/** 숨었다가 나와서 쏠 지점을 찾는 EQS (내 주변에서 타깃이 보이는 가까운 지점) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover")
	TObjectPtr<UEnvQuery> PeekQuery = nullptr;

	/** 플레이어 조준 방향과 "플레이어 → 나" 방향 사이 각도가 이 값(도) 이하면 조준당한 것으로 본다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "1.0", ClampMax = "90.0"))
	float AimConeDeg = 12.f;

	/** 조준당했을 때 숨을 확률 (숨을 기회마다 한 번 추첨) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CoverChance = 0.7f;

	/** 조준을 알아챈 뒤 숨기 시작할 때까지 반응 시간(초) 최소·최대 (날아오는 화살은 반응 시간 없이 바로) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.0"))
	float CoverReactionMin = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.0"))
	float CoverReactionMax = 0.6f;

	/** 조준이 풀린 뒤 숨어서 기다리는 시간(초) 최소·최대 — 그 뒤 엿보러 나간다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.0"))
	float HideMinSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.0"))
	float HideMaxSeconds = 1.0f;

	/** 조준이 계속돼도 이 시간(초)이 지나면 엿보러 나간다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.1"))
	float MaxHideSeconds = 4.f;

	/** 엄폐 행동이 끝난 뒤 다시 숨을 수 있을 때까지(초) — 엿보고 쏠 시간을 준다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.0"))
	float CoverCooldown = 3.f;

	/** 공격이 끝난 뒤 지금 거리 그대로 옆으로 잠깐 이동할 확률 (0이면 하지 않음 — 원거리 몹의 "제자리 근처" 움직임) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SidestepChance = 0.f;

	/** 방어 반응으로 마법 쉴드를 쓸 때 도는 반경(cm) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Defense", meta = (ClampMin = "0.0"))
	float ShieldStrafeRadius = 900.f;

	// --- 순찰 ---
	/** 순찰 경로 태그 (STT_GetNextPatrolLocation에 넘긴다) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol")
	FName PatrolTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (ClampMin = "0.0"))
	float PatrolWaitSeconds = 5.f;

	// --- 공격 목록 ---
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks", meta = (TitleProperty = "DebugName"))
	TArray<FLeeEnemyAttackEntry> Attacks;
};
