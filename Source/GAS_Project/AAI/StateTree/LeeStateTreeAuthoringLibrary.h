// Fill out your copyright notice in the Description page of Project Settings.
// 26.09.22 신규 작성 — StateTree 에셋을 C++로 자동 저작하기 위한 에디터 전용 라이브러리

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LeeStateTreeAuthoringLibrary.generated.h"

class UStateTree;
class UEnvQuery;
class UEnvQueryContext;
class UStateTreeTaskBlueprintBase;

/** 26.11.08 추가 - Enemy가 플레이어 공격을 막는 방식 (트리 자동 생성 시 선택) */
UENUM(BlueprintType)
enum class ELeeEnemyGuardStyle : uint8
{
	/** 반응 가드 없음 (기존 동작) */
	None,
	/** 플레이어 공격에 확률적으로 가드 + 퍼펙트 가드 후 반격 */
	Reactive,
	/** 방패 위주: 가드한 채 접근, 높은 가드 확률, 스태미나가 낮으면 후퇴 */
	ShieldFocused,
	/** 마법 Enemy: 가드 대신 마법 쉴드 (퍼펙트 없음) */
	MagicShield,
};

/** 26.12.03 추가 - 원거리 AI 위치 EQS 종류 (BuildRangedPositionQuery) */
UENUM(BlueprintType)
enum class ELeeRangedQueryKind : uint8
{
	/** 내 주변에서 타깃 눈에 안 보이는 지점 (엄폐) */
	Cover,
	/** 내 주변 가까운 곳에서 타깃이 보이는 지점 (숨었다가 엿보고 쏘기) */
	Peek,
	/** 내 주변에서 타깃이 보이는 지점 (시야가 막혔을 때 조금 옮기기) */
	NearReposition,
};

/**
 * Enemy 전투 StateTree를 생성할 때 쓰는 빌드 설정.
 * 어빌리티 태그를 C++에 하드코딩하지 않고 호출 측(파이썬/BP)에서 넘기도록 분리했다.
 */
USTRUCT(BlueprintType)
struct FLeeEnemyTreeBuildConfig
{
	GENERATED_BODY()

	/** 근접 + 원거리 겸용 아키타입이면 true, 근접 전용이면 false */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	bool bCanRangedAttack = false;

	/** 약공격 어빌리티 태그 (Lee Activate Ability Task가 이 태그로 어빌리티를 찾는다) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	FGameplayTag LightAttackAbilityTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	FGameplayTag HeavyAttackAbilityTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	FGameplayTag RangedAttackAbilityTag;

	/** 강공격 가중치를 올릴 타겟 상태 태그 (예: 그로기). 비어 있으면 해당 Consideration을 붙이지 않는다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	FGameplayTag TargetVulnerableTag;

	/** 가드 스트래핑을 섞을지 여부. false면 일반 스트래핑만 사용한다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	bool bUseGuardStrafe = true;

	/**
	 * 원거리 아키타입(bCanRangedAttack=true)일 때 Close 티어의 스트래핑 반경.
	 * 근접형의 기본 반경(350, StrafeAroundTarget 자체 기본값)보다 훨씬 크게 둬서
	 * "원을 그리며 맴돈다"가 아니라 "거리를 벌리며 물러난다"처럼 보이게 한다.
	 * 근접 전용(bCanRangedAttack=false)에는 적용하지 않는다(기존 동작 유지).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	float RangedCloseRetreatRadius = 900.f;

	/** 원거리 공격 재발사 최소 간격(초). 이 시간이 지나기 전에는 RangedAttack State에 진입하지 않는다(R7) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	float RangedMinFireInterval = 2.0f;

	/**
	 * 26.10.21 추가 — 원거리 공격 GA의 쿨다운 태그 (예: Souls.Cooldown.Morgana.Ranged).
	 * 지정하면 이 태그가 있는 동안 RangedAttack State에 진입하지 않는다 (GA 쿨타임과 자동으로 맞춰진다).
	 * 비어 있으면 조건을 붙이지 않는다(기존 동작).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	FGameplayTag RangedCooldownTag;

	/**
	 * 26.10.21 추가 — 원거리 공격을 못 쓰는 동안(쿨타임) 재배치할 지점을 고르는 EQS.
	 * 지정하면 Mid/Far 티어에 RangedAttack 다음 순서로 Reposition State를 만든다.
	 * 비어 있으면 Reposition을 만들지 않는다(기존 동작).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring")
	TObjectPtr<UEnvQuery> RangedRepositionQuery = nullptr;

	// --- 26.11.08 추가 - 반응 가드 / 방패 / 마법 쉴드 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Guard")
	ELeeEnemyGuardStyle GuardStyle = ELeeEnemyGuardStyle::None;

	/** 플레이어 공격 판정 구간 1회당 가드(또는 쉴드)할 확률 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Guard")
	float GuardChance = 0.5f;

	/** 가드하기로 했을 때 퍼펙트 가드를 노릴 확률 (MagicShield는 무시) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Guard")
	float PerfectGuardChance = 0.3f;

	/** 판정 시작 몇 초 전에 가드를 올릴지 (GA_Guard PerfectGuardWindow보다 작게) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Guard")
	float PerfectGuardLeadTime = 0.1f;

	/** (방패 위주) 스태미나 비율이 이 값보다 낮으면 후퇴 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Guard")
	float RetreatStaminaRatio = 0.3f;

	/** 퍼펙트 가드 후 반격 어빌리티 태그. 비어 있으면 LightAttackAbilityTag를 쓴다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Guard")
	FGameplayTag CounterAttackAbilityTag;

	// --- 26.11.10 추가 - AOE 공격 (비어 있으면 해당 상태를 만들지 않는다) ---
	/** 자기 중심 AOE 어빌리티 태그 — Close 맨 앞 AoeAttack 상태 + 마법 쉴드 상태에서 함께 사용 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Aoe")
	FGameplayTag AoeSelfAbilityTag;

	/** 자기 중심 AOE 쿨다운 태그 — 이 태그가 있는 동안 AoeAttack 상태에 들어가지 않는다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Aoe")
	FGameplayTag AoeSelfCooldownTag;

	/** 자기 중심 AOE를 쓰는 최대 대상 거리(cm) — AOE 반경보다 작게 둬야 원 안에 있을 때만 쓴다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Aoe")
	float AoeSelfMaxDistance = 350.f;

	/** 대상 발밑 AOE 어빌리티 태그 — Mid/Far 맨 앞 AoeTargetAttack 상태에서 사용 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Aoe")
	FGameplayTag AoeTargetAbilityTag;

	/** 대상 발밑 AOE 쿨다운 태그 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|AI|Authoring|Aoe")
	FGameplayTag AoeTargetCooldownTag;
};

/**
 * StateTree 에셋을 코드로 생성·배선·컴파일·저장하는 에디터 전용 라이브러리.
 * StateTreeEditorModule이 공개한 저작 API(AddChildState/AddTask/AddPropertyBinding)를 감싸
 * BlueprintCallable로 노출하므로, 에디터 파이썬에서 한 줄로 호출할 수 있다.
 *
 * 생성 정책: 기존 에셋을 절대 덮어쓰지 않는다. 같은 이름이 있으면 _v01, _v02 로
 * 새 버전을 만들어 손으로 튜닝한 내용이 사라지지 않게 한다.
 */
UCLASS()
class GAS_PROJECT_API ULeeStateTreeAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Enemy 전투용 StateTree 에셋을 새 버전으로 생성한다.
	 * @param PackagePath    생성 위치 (예: "/Game/AI/StateTree")
	 * @param BaseAssetName  버전 접미사를 뺀 기본 이름 (예: "ST_Enemy_Melee")
	 * @param Config         아키타입·어빌리티 태그 설정
	 * @return 생성·컴파일·저장에 성공한 에셋. 실패하면 nullptr
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static UStateTree* BuildEnemyCombatStateTree(const FString& PackagePath, const FString& BaseAssetName, const FLeeEnemyTreeBuildConfig& Config);

	/** BaseAssetName 기준으로 아직 쓰이지 않은 _vNN 이름을 찾아 반환한다 (덮어쓰기 방지용) */
	UFUNCTION(BlueprintPure, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static FString MakeVersionedAssetName(const FString& PackagePath, const FString& BaseAssetName);

#pragma region 26.09.22 추가 - 파이썬 호출용 FName 버전
	/**
	 * 태그를 FName으로 받는 버전. 위 함수와 동작은 같다.
	 * 파이썬은 FGameplayTag를 문자열로 만들 수 없어(엔진 제약) 구조체 버전을 호출할 수 없다.
	 * 이 함수가 이름을 태그로 변환해 준 뒤 위 함수에 넘긴다.
	 * 비어 있는 이름은 "지정 안 함"으로 처리하고, 등록되지 않은 이름이면 경고 후 중단한다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static UStateTree* BuildEnemyCombatStateTreeByTagNames(
		const FString& PackagePath,
		const FString& BaseAssetName,
		bool bCanRangedAttack,
		FName LightAttackTagName,
		FName HeavyAttackTagName,
		FName RangedAttackTagName,
		FName TargetVulnerableTagName,
		bool bUseGuardStrafe = true,
		float RangedCloseRetreatRadius = 900.f,
		float RangedMinFireInterval = 2.0f,
		FName RangedCooldownTagName = NAME_None,
		UEnvQuery* RangedRepositionQuery = nullptr,
		FName GuardStyleName = NAME_None,
		float GuardChance = 0.5f,
		float PerfectGuardChance = 0.3f,
		float PerfectGuardLeadTime = 0.1f,
		float RetreatStaminaRatio = 0.3f,
		FName CounterAttackTagName = NAME_None,
		FName AoeSelfTagName = NAME_None,
		FName AoeSelfCooldownTagName = NAME_None,
		float AoeSelfMaxDistance = 350.f,
		FName AoeTargetTagName = NAME_None,
		FName AoeTargetCooldownTagName = NAME_None);
#pragma endregion

#pragma region 26.10.21 추가 - 원거리 재배치용 EQS 자동 생성
	/**
	 * EQS의 Generator/Test 설정값을 전부 문자열로 만들어 로그에 찍고 반환한다.
	 * EQS 노드 속성은 Python에 노출되지 않아 C++ 리플렉션으로 읽는다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static FString DescribeEnvQuery(UEnvQuery* Query);

	/**
	 * 원거리 재배치용 EQS(Generator = Points: Circle)에 필터 2개를 추가하고 저장한다. 기존 테스트는 그대로 둔다.
	 * - 현재 위치(Querier)에서 MinMoveDistance 미만인 지점 제외 → 반드시 자리를 옮기게
	 * - 원 중심(공격 대상)까지 시야가 막힌 지점 제외 → 다음 사격이 가능하게 (지점은 SightHeightOffset 높이에서 검사)
	 * 같은 필터가 이미 있으면 다시 추가하지 않는다(여러 번 호출해도 안전).
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddRangedRepositionFilters(UEnvQuery* Query, float MinMoveDistance = 300.f, float SightHeightOffset = 100.f);
#pragma endregion

#pragma region 26.11.12 추가 - 기존 트리의 Idle 아래에 순찰 붙이기
	/**
	 * 이미 있는 Enemy StateTree의 Root/Idle 아래에 순찰 상태 두 개를 붙이고 컴파일·저장한다 (에셋을 직접 수정).
	 *   PatrolMove : PatrolTaskClass(다음 순찰 위치 계산) + MoveTo(목적지 = NextPatrolLocation 바인딩) → 끝나면 PatrolWait
	 *   PatrolWait : WaitSeconds 뒤 지연 전이 → PatrolMove
	 * 전투 전환은 Idle에 원래 있던 OnTick 전이(Close/Mid/Far 조건)가 그대로 맡는다.
	 * Idle에 이미 자식 상태가 있으면 중복 방지를 위해 아무것도 하지 않고 false를 반환한다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddIdlePatrol(UStateTree* StateTree, TSubclassOf<UStateTreeTaskBlueprintBase> PatrolTaskClass, FName PatrolTag, float WaitSeconds = 5.f);

	/**
	 * 이미 있는 Enemy StateTree의 Mid/Approach, Far/Approach에 "거리 구간이 바뀌면 Root로" OnTick 전이를 붙이고 컴파일·저장한다.
	 *   Mid/Approach : bIsFarTier 또는 bIsCloseTier가 true → Root
	 *   Far/Approach : bIsMidTier 또는 bIsCloseTier가 true → Root
	 * 이미 붙어 있으면(같은 트리에 두 번 실행) 해당 상태는 건너뛴다. 붙인 상태 수를 반환한다 (실패 시 -1).
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static int32 AddApproachTierTransitions(UStateTree* StateTree);
#pragma endregion

#pragma region 26.11.13 추가 - 가드 스트레이프 뒤 제자리 대기(Hold)
	/**
	 * 이미 있는 Enemy StateTree의 Close/GuardStrafe 뒤에 제자리 대기 상태를 붙이고 컴파일·저장한다 (에셋을 직접 수정).
	 *   GuardStrafe : MoveMinSeconds~MoveMaxSeconds 동안 한 방향으로만 이동(도중 방향 전환 없음) → 끝나면 Hold
	 *   Hold        : HoldGuard(방패 가드 + 바라보기) / HoldIdle(바라보기만) 중 랜덤, HoldSeconds±HoldVariance 뒤 Root
	 *                 공격 감지 시 Reactive Guard, 중거리/원거리로 벗어나면 Root
	 * 이미 Hold 상태가 있으면 아무것도 하지 않고 false를 반환한다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddGuardStrafeHold(UStateTree* StateTree, float MoveMinSeconds = 1.5f, float MoveMaxSeconds = 2.5f,
		float HoldSeconds = 2.5f, float HoldVariance = 0.5f);

	/**
	 * 26.11.13 추가 - AddGuardStrafeHold로 만든 Hold에 Close/Retreat(스태미나 부족 물러나기)도 연결하고 컴파일·저장한다.
	 *   Retreat : RetreatRadius로 MoveMin~MoveMax 동안 한 번만 물러남(방향 전환 없음) → 끝나면 Hold
	 *   Hold    : 전이를 다시 구성 — 공격 감지 → Reactive Guard / 원거리 → Root /
	 *             HoldSeconds±HoldVariance 지남 + 스태미나 ≥ Retreat 기준값 → Root (모자라면 계속 쉰다).
	 *             물러나면 중거리가 되므로 "중거리 → Root" 전이는 두지 않는다.
	 * Retreat이나 Hold가 없으면 false.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddRetreatHold(UStateTree* StateTree, float RetreatRadius = 500.f, float MoveMinSeconds = 1.5f, float MoveMaxSeconds = 2.5f,
		float HoldSeconds = 2.5f, float HoldVariance = 0.5f);

	/**
	 * 26.11.13 추가 - 원거리 적(Mid/Far)의 Reposition(EQS 이동) 뒤에 대기 상태를 붙이고 컴파일·저장한다. EQS 이동 자체는 그대로 둔다.
	 *   Reposition     : 완료되면 Root 대신 RepositionHold
	 *   RepositionHold : 타겟을 바라보며 HoldSeconds±HoldVariance 대기 → Root
	 *                    매 틱 같은 구간의 AoeTargetAttack·RangedAttack으로 가 보고, 진입 조건이 맞으면 바로 공격
	 *                    다른 거리 구간이 되면 Root
	 * 이미 RepositionHold가 있는 구간은 건너뛴다. 붙인 구간 수를 반환한다 (실패 시 -1).
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static int32 AddRepositionHold(UStateTree* StateTree, float HoldSeconds = 2.5f, float HoldVariance = 0.5f);

	/**
	 * 26.11.13 추가 - 근접 공격(Close/MeleeAttack의 자식)이 끝나면 바로 다시 공격하지 않고 잠깐 쉬게 하고 컴파일·저장한다.
	 *   LightAttack/HeavyAttack : 완료되면 Root 대신 AttackRecover (실패 전이는 그대로)
	 *   AttackRecover           : RecoverGuard(방패 가드 + 바라보기) / RecoverIdle(바라보기만) 중 랜덤,
	 *                             RecoverSeconds±RecoverVariance 뒤 Root. 공격 감지 → Reactive Guard, 중·원거리 → Root
	 * 이미 AttackRecover가 있으면 false.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddAttackRecover(UStateTree* StateTree, float RecoverSeconds = 1.25f, float RecoverVariance = 0.25f);
#pragma endregion

#pragma region 26.11.22 추가 - 바짝 붙으면 토큰 우선 예약 후 즉시 공격
	/**
	 * 이미 있는 Enemy StateTree에 PriorityAttack 상태를 붙이고 컴파일·저장한다 (에셋을 직접 수정).
	 *   PriorityAttack : Root 자식, Close 바로 앞(Counter·Reactive Guard 뒤). 진입 조건 =
	 *                    Close 구간 + 거리 ≤ TriggerDistance + 마지막 우선 공격 후 Interval초 경과
	 *                    (+ Retreat가 있으면 스태미나가 후퇴 기준 이상).
	 *                    자식은 기존 MeleeAttack과 같은 약/강 Utility 가중 랜덤이며, 토큰을 정원 무시로 예약한다.
	 *                    끝나면 AttackRecover(없으면 Root)로 간다.
	 *   끊기 전이       : Close의 대기 상태(GuardStrafe·Strafe·Hold·AttackRecover 등)에 같은 조건의 OnTick 전이를 붙인다.
	 *                    MeleeAttack·AoeAttack(이미 공격 중)·Retreat와 Root의 Counter·Reactive Guard·Magic Shield는 끊지 않는다.
	 * 이미 PriorityAttack이 있거나 Close/MeleeAttack이 없으면 false.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddPriorityCloseAttack(UStateTree* StateTree, float TriggerDistance = 150.f, float Interval = 1.5f);
#pragma endregion

#pragma region 26.11.25 추가 - 플레이어 둘레 빈 지점으로 접근
	/**
	 * Mid/Approach, Far/Approach의 MoveTo(플레이어 직행)를 끄고, EQS로 고른 "플레이어 둘레 빈 지점"으로
	 * 다가가는 Lee Move To EQS Location을 넣은 뒤 컴파일·저장한다 (에셋을 직접 수정하므로 복사본에 쓴다).
	 * 빈 지점이 없으면 예전처럼 플레이어에게 직행한다. 이미 적용된 Approach는 건너뛴다.
	 * 반환: 바꾼 Approach 수, 실패 시 -1
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static int32 UseOpenSpotApproach(UStateTree* StateTree, UEnvQuery* ApproachQuery, float RequeryInterval = 0.5f);
#pragma endregion

#pragma region 26.12.01 추가 - HitReact 상태 (가드·패링 / 회피·퍼펙트 회피)
	/**
	 * 기존 트리의 반응 가드 상태(GuardStateName: "Reactive Guard" 또는 "Magic Shield")를
	 * Root/HitReact 아래로 옮기고, 형제로 Dodge(회피·퍼펙트 회피) 상태를 추가한 뒤 컴파일·저장한다.
	 * - 가드 상태로 가던 전이는 HitReact로 바꾸고, Close 아래 행동 상태마다 "회피 감지 → HitReact" 전이를 더한다.
	 * - 퍼펙트 회피 반격용 Counter 상태가 없으면 CounterAttackTagName 어빌리티로 만든다.
	 * 이미 HitReact가 있으면 아무것도 하지 않는다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddHitReactState(UStateTree* StateTree, FName GuardStateName, FName CounterAttackTagName);

	/**
	 * 26.12.02 추가 - 보스 트리(Close 상태 없이 Root 아래에 상태가 나열된 구조)에 "Reactive Dodge" 상태를 가드 상태 바로 뒤에 넣고 컴파일·저장한다.
	 * - 진입: 근접 거리 + 회피 감지(bShouldDodgeNow) → 회피 어빌리티(Ability_Dodge) 실행
	 * - 가드 상태로 가는 전이가 있는 상태마다 "회피 감지 → Reactive Dodge" 전이를 더한다
	 * - 퍼펙트 회피(CounterWindow)면 바로 Counter 상태로 간다
	 * 이미 Reactive Dodge가 있으면 아무것도 하지 않는다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static bool AddBossDodgeState(UStateTree* StateTree, FName GuardStateName);
#pragma endregion

#pragma region 26.12.02 추가 - 일반 적 공용 전투 트리
	/**
	 * 일반 적이 함께 쓰는 공용 전투 StateTree를 새 버전으로 만든다 (기존 에셋은 덮어쓰지 않는다).
	 * 트리에는 숫자가 없고, 모든 값은 컨트롤러의 CombatData(ULeeEnemyCombatData)를 평가기가 옮긴 출력에 바인딩한다.
	 * 구조: Root → Combat(React / Attack / Maneuver / Recover) + Idle(순찰)
	 * @param PatrolTaskClass 순찰 지점을 구하는 BP 태스크 (STT_GetNextPatrolLocation). 비우면 순찰 없이 제자리 대기
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static UStateTree* BuildSharedEnemyCombatTree(const FString& PackagePath, const FString& BaseAssetName, TSubclassOf<UStateTreeTaskBlueprintBase> PatrolTaskClass);
#pragma endregion

#pragma region 26.12.03 추가 - 원거리 AI 위치 EQS
	/**
	 * 원거리 AI가 쓰는 위치 EQS를 새로 만들어 저장한다 (같은 이름이 있으면 만들지 않고 그 에셋을 돌려준다).
	 * 생성기: 내 주변 도넛(InnerRadius~OuterRadius). 필터: 경로 있음, 타깃까지 시야(Kind에 따라 막힘/트임),
	 * 타깃과 최소 거리, 다른 적과 150cm 이상. 점수: 나에게서 가까울수록 높음.
	 * @param TargetContext 공격 대상 컨텍스트 (EQS_Context_AttackTarget)
	 * 주의: 에디터 그래프 없이 만든 에셋이라 EQS 에디터에서 열어 저장하지 않는다 (값은 이 함수로 다시 만든다)
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|AI|Authoring", meta = (DevelopmentOnly))
	static UEnvQuery* BuildRangedPositionQuery(const FString& PackagePath, const FString& AssetName, ELeeRangedQueryKind Kind,
		TSubclassOf<UEnvQueryContext> TargetContext, float InnerRadius, float OuterRadius, float MinTargetDistance);
#pragma endregion
};
