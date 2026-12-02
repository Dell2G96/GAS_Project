// Fill out your copyright notice in the Description page of Project Settings.
// 26.09.22 신규 작성 — StateTree 에셋 자동 저작 구현

#include "LeeStateTreeAuthoringLibrary.h"

#if WITH_EDITOR

#include "AIController.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorModule.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "Conditions/StateTreeCommonConditions.h"
#include "Tasks/StateTreeMoveToTask.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"

#include "GAS_Project/AAI/StateTree/LeeStateTreeConditions_Combat.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeConsiderations_Combat.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeEvaluator_CombatContext.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeTask_ClaimAttackToken.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeTask_FaceTarget.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeTask_MaintainGuard.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeNodes_Guard.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeNodes_Dodge.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeNodes_Combat.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeTask_MoveToEQSLocation.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeTask_SetMovementGait.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeTask_StrafeAroundTarget.h"
#include "GAS_Project/AAI/LeeStateTreeTask_MeleeAttack.h"

#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryOption.h"
#include "EnvironmentQuery/EnvQueryTest.h"
#include "EnvironmentQuery/Contexts/EnvQueryContext_Querier.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_OnCircle.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Distance.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Trace.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Pathfinding.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_Donut.h"
#include "GAS_Project/AAI/StateTree/LeeEnvQueryContext_OtherEnemies.h"
#include "GAS_Project/AAI/StateTree/LeeStateTreeNodes_Cover.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace LeeAuthoring
{
	/**
	 * Consideration을 State에 추가한다.
	 * 엔진이 AddTask<T>/AddEnterCondition<T>는 제공하는데 Consideration용 헬퍼만 없어서
	 * AddTask의 구현을 그대로 본떠 만들었다.
	 * ID 발급과 Instance 초기화를 빼먹으면 컴파일은 통과하지만 런타임에 바인딩이 깨진다.
	 */
	template<typename T, typename... TArgs>
	TStateTreeEditorNode<T>& AddConsideration(UStateTreeState& State, TArgs&&... InArgs)
	{
		FStateTreeEditorNode& Item = State.Considerations.AddDefaulted_GetRef();
		Item.ID = FGuid::NewGuid();
		Item.Node.InitializeAs<T>(Forward<TArgs>(InArgs)...);
		const FStateTreeNodeBase& Node = Item.Node.GetMutable<FStateTreeNodeBase>();
		if (const UScriptStruct* InstanceType = Cast<const UScriptStruct>(Node.GetInstanceDataType()))
		{
			Item.Instance.InitializeAs(InstanceType);
		}
		return static_cast<TStateTreeEditorNode<T>&>(Item);
	}

	/** Evaluator가 내보낸 bool 출력(거리 티어 플래그 등)을 State 진입 조건으로 거는 헬퍼 */
	inline void AddBoolTierCondition(UStateTreeEditorData& EditorData, UStateTreeState& State,
	                                 const FStateTreeEditorNode& EvalNode, const FString& SourceProperty)
	{
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Cond = State.AddEnterCondition<FStateTreeCompareBoolCondition>();
		Cond.GetInstanceData().bRight = true;
		EditorData.AddPropertyBinding(EvalNode, SourceProperty, Cond, TEXT("bLeft"));
	}

	/**
	 * 26.11.12 추가 - Evaluator의 거리 구간 플래그(TierProperty)가 true가 되면 Root로 돌아가 다시 고르는 OnTick 전이.
	 * 추격(Approach) 중 거리 구간이 바뀌어도 MoveTo가 끝날 때까지 상태가 유지되던 문제를 막는다.
	 */
	inline void AddTierChangeTransition(UStateTreeEditorData& EditorData, UStateTreeState& State, UStateTreeState& Root,
	                                    const FStateTreeEditorNode& EvalNode, const FString& TierProperty)
	{
		FStateTreeTransition& Transition = State.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root);
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Cond = Transition.AddCondition<FStateTreeCompareBoolCondition>();
		Cond.GetInstanceData().bRight = true;
		EditorData.AddPropertyBinding(EvalNode, TierProperty, Cond, TEXT("bLeft"));
	}
}

/**
 * PackagePath 안에서 아직 쓰이지 않은 _vNN 이름을 찾는다.
 * 덮어쓰기 대신 새 버전을 만드는 정책이라, 손으로 튜닝한 이전 버전이 보존된다.
 */
FString ULeeStateTreeAuthoringLibrary::MakeVersionedAssetName(const FString& PackagePath, const FString& BaseAssetName)
{
	for (int32 Version = 1; Version <= 99; ++Version)
	{
		const FString Candidate = FString::Printf(TEXT("%s_v%02d"), *BaseAssetName, Version);
		const FString PackageName = PackagePath / Candidate;
		if (!FPackageName::DoesPackageExist(PackageName) && !FindPackage(nullptr, *PackageName))
		{
			return Candidate;
		}
	}
	return FString();
}

/**
 * Enemy 전투 StateTree를 통째로 생성한다.
 * 구조: Root → 거리 티어(Close/Mid/Far) → 각 티어의 행동 State.
 * Close 아래의 MeleeAttack만 Utility 선택(Consideration 기반)을 쓰고 나머지는 순서 선택을 쓴다.
 */
UStateTree* ULeeStateTreeAuthoringLibrary::BuildEnemyCombatStateTree(const FString& PackagePath, const FString& BaseAssetName, const FLeeEnemyTreeBuildConfig& Config)
{
	const FString AssetName = MakeVersionedAssetName(PackagePath, BaseAssetName);
	if (AssetName.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] 사용 가능한 버전 이름을 찾지 못했습니다: %s"), *BaseAssetName);
		return nullptr;
	}

	const FString PackageName = PackagePath / AssetName;
	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] 패키지 생성 실패: %s"), *PackageName);
		return nullptr;
	}

	UStateTree* StateTree = NewObject<UStateTree>(Package, UStateTree::StaticClass(), *AssetName,
		RF_Public | RF_Standalone | RF_Transactional);

	// --- EditorData + Schema 구성 (UStateTreeFactory::FactoryCreateNew와 동일한 절차) ---
	const TNonNullSubclassOf<UStateTreeEditorData> EditorDataClass =
		FStateTreeEditorModule::GetModule().GetEditorDataClass(UStateTreeAIComponentSchema::StaticClass());
	UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(StateTree, EditorDataClass, NAME_None, RF_Transactional);
	EditorData->Schema = NewObject<UStateTreeSchema>(EditorData, UStateTreeAIComponentSchema::StaticClass());
	StateTree->EditorData = EditorData;

	// --- 전투 컨텍스트 Evaluator: 거리/각도/티어/토큰 컴포넌트를 매 프레임 산출해 트리 전체에 공급 ---
	TStateTreeEditorNode<FLeeStateTreeEvaluator_CombatContext>& Eval =
		EditorData->AddEvaluator<FLeeStateTreeEvaluator_CombatContext>();

	UStateTreeState& Root = EditorData->AddRootState();
	Root.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;

	// ---------------------------------------------------------------------
	// 26.11.08 추가 - 반응 가드 / 방패 / 마법 쉴드 (Root 맨 앞 = 가장 먼저 검사)
	// ---------------------------------------------------------------------
	const bool bUseReactiveGuard = Config.GuardStyle == ELeeEnemyGuardStyle::Reactive
		|| Config.GuardStyle == ELeeEnemyGuardStyle::ShieldFocused;
	const bool bShieldFocused = Config.GuardStyle == ELeeEnemyGuardStyle::ShieldFocused;
	UStateTreeState* ReactiveGuardState = nullptr;

	if (Config.GuardStyle != ELeeEnemyGuardStyle::None)
	{
		// 평가기가 플레이어 공격을 감지하도록 확률을 넣는다 (0이면 감지하지 않음)
		FLeeCombatContextInstanceData& EvalData = Eval.GetInstanceData();
		EvalData.GuardChance = Config.GuardChance;
		EvalData.PerfectGuardChance = (Config.GuardStyle == ELeeEnemyGuardStyle::MagicShield) ? 0.f : Config.PerfectGuardChance;
		EvalData.PerfectGuardLeadTime = Config.PerfectGuardLeadTime;
	}

	if (bUseReactiveGuard)
	{
		// 반격: 퍼펙트 가드 성공 시 GA_Guard가 거는 CounterWindow 태그가 있는 동안 반격 공격
		const FGameplayTag CounterTag = Config.CounterAttackAbilityTag.IsValid() ? Config.CounterAttackAbilityTag : Config.LightAttackAbilityTag;
		if (CounterTag.IsValid())
		{
			UStateTreeState& Counter = Root.AddChildState(TEXT("Counter"));
			TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& WindowCond =
				Counter.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
			WindowCond.GetInstanceData().Tag = MyTags::Souls::Status_CounterWindow;

			TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& CounterTask = Counter.AddTask<FLeeStateTreeTask_ActivateAbility>();
			CounterTask.GetInstanceData().AbilityTag = CounterTag;

			Counter.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
			Counter.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		}

		// 반응 가드: 근접 거리에서 플레이어 공격을 감지하면 제자리 가드
		UStateTreeState& Guard = Root.AddChildState(TEXT("Reactive Guard"));
		LeeAuthoring::AddBoolTierCondition(*EditorData, Guard, Eval, TEXT("bIsCloseTier"));
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithGuard>& GuardCond =
			Guard.AddEnterCondition<FLeeStateTreeCondition_CanReactWithGuard>();
		EditorData->AddPropertyBinding(Eval, TEXT("bShouldGuardNow"), GuardCond, TEXT("bShouldGuardNow"));
		EditorData->AddPropertyBinding(Eval, TEXT("bIsTargetInFront"), GuardCond, TEXT("bIsTargetInFront"));

		TStateTreeEditorNode<FLeeStateTreeTask_ReactiveGuard>& GuardTask = Guard.AddTask<FLeeStateTreeTask_ReactiveGuard>();
		GuardTask.GetInstanceData().MinDuration = 10.f; // 위협 종료로 끝나므로 시간으로는 끝나지 않게
		GuardTask.GetInstanceData().MaxDuration = 10.f;
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), GuardTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(Eval, TEXT("bGuardThreatActive"), GuardTask, TEXT("bGuardThreatActive"));

		Guard.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		Guard.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		ReactiveGuardState = &Guard;
	}
	else if (Config.GuardStyle == ELeeEnemyGuardStyle::MagicShield)
	{
		// 마법 쉴드: 근접 거리에서 플레이어 공격을 감지하면 쉴드 (재사용 대기 중이면 건너뜀)
		UStateTreeState& Shield = Root.AddChildState(TEXT("Magic Shield"));
		LeeAuthoring::AddBoolTierCondition(*EditorData, Shield, Eval, TEXT("bIsCloseTier"));
		LeeAuthoring::AddBoolTierCondition(*EditorData, Shield, Eval, TEXT("bShouldGuardNow"));
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& CooldownCond =
			Shield.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
		CooldownCond.GetInstanceData().Tag = MyTags::Souls::Cooldown_MagicShield;
		CooldownCond.GetInstanceData().bInvert = true;

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& ShieldTask = Shield.AddTask<FLeeStateTreeTask_ActivateAbility>();
		ShieldTask.GetInstanceData().AbilityTag = MyTags::Souls::Ability_MagicShield;
		// 쉴드는 공격 태그(Status_Attack_Attacking)가 없으므로 태그 폴링으로 끝내면 안 된다
		ShieldTask.GetInstanceData().bUseTagPollingFallback = false;

		// 26.11.11 수정 - 쉴드와 자기 중심 AOE를 동시에 쓰면 너무 어려워 쉴드 상태에서 AOE를 뺐다.
		// 근접 거리에서는 쉴드(이 상태) 또는 Close/AoeAttack 상태 중 하나만 고른다.

		// 26.11.08 추가 - 쉴드 중에는 플레이어를 바라본 채 옆·뒤로 스트레이프하며 거리를 벌린다.
		// 상태 종료는 쉴드 어빌리티 종료로만 결정되게 하고(완료 판정 제외), 2초 안에 거리가 벌어지도록 반경 회복을 빠르게 한다.
		TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& ShieldGait = Shield.AddTask<FLeeStateTreeTask_SetMovementGait>();
		// 26.11.08 수정 - Run(450)은 다른 스트레이프(Walk 200)보다 2배 이상 빨라 부자연스러워 Walk로 통일
		ShieldGait.GetInstanceData().Gait = ELeeMovementGait::Walk;

		TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& ShieldStrafe = Shield.AddTask<FLeeStateTreeTask_StrafeAroundTarget>();
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), ShieldStrafe, TEXT("TargetActor"));
		ShieldStrafe.GetNode().bConsideredForCompletion = false;
		ShieldStrafe.GetInstanceData().StrafeRadius = Config.RangedCloseRetreatRadius;
		ShieldStrafe.GetInstanceData().RadiusRecoverySpeed = 450.f;
		ShieldStrafe.GetInstanceData().MinDuration = 10.f;
		ShieldStrafe.GetInstanceData().MaxDuration = 10.f;

		Shield.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		FStateTreeTransition& ShieldFailed = Shield.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		ShieldFailed.bDelayTransition = true;
		ShieldFailed.DelayDuration = 0.5f;
	}

	// 거리 티어를 State로 나누는 이유: Consideration 하나로 뭉치면 "가까운데 원거리를 쏘는" 조합을
	// 점수로만 막아야 해서 튜닝이 어렵다. 티어는 진입 조건으로 잘라내는 편이 예측 가능하다.
	UStateTreeState& CloseState = Root.AddChildState(TEXT("Close"));
	CloseState.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	LeeAuthoring::AddBoolTierCondition(*EditorData, CloseState, Eval, TEXT("bIsCloseTier"));

	UStateTreeState& MidState = Root.AddChildState(TEXT("Mid"));
	MidState.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	LeeAuthoring::AddBoolTierCondition(*EditorData, MidState, Eval, TEXT("bIsMidTier"));

	UStateTreeState& FarState = Root.AddChildState(TEXT("Far"));
	FarState.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	LeeAuthoring::AddBoolTierCondition(*EditorData, FarState, Eval, TEXT("bIsFarTier"));

	// ---------------------------------------------------------------------
	// Close: 근접 공격 → (토큰 부족 시) 가드 스트래핑 → 일반 스트래핑
	// ---------------------------------------------------------------------
	// 근접 태그가 둘 다 비어 있으면 MeleeAttack 부모 자체를 만들지 않는다.
	// 자식 없는 부모가 남으면 Close 진입 때마다 선택 실패만 반복한다(26.10.20).
	const bool bHasAnyMeleeTag = Config.LightAttackAbilityTag.IsValid() || Config.HeavyAttackAbilityTag.IsValid();
	if (!bHasAnyMeleeTag)
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] 근접 어빌리티 태그(Light/Heavy)가 모두 비어 있어 MeleeAttack State를 만들지 않습니다: %s"), *AssetName);
	}

	if (bHasAnyMeleeTag)
	{
		UStateTreeState& MeleeParent = CloseState.AddChildState(TEXT("MeleeAttack"));
		// 약/강 선택은 Consideration 점수 기반. 항상 최고점만 고르면 패턴이 읽히므로
		// 점수 가중 랜덤을 써서 같은 상황에서도 행동이 갈리게 한다.
		MeleeParent.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandomWeightedByUtility;

		// 부모에서 "근접 공격 중 하나라도 토큰을 잡을 수 있는가"를 먼저 걸러
		// 자식 두 개를 헛되이 평가하지 않게 한다.
		TStateTreeEditorNode<FLeeStateTreeCondition_CanClaimAnyMeleeAttack>& AnyMeleeCond =
			MeleeParent.AddEnterCondition<FLeeStateTreeCondition_CanClaimAnyMeleeAttack>();
		EditorData->AddPropertyBinding(Eval, TEXT("AttackTokenComponent"), AnyMeleeCond, TEXT("TokenComponent"));
		EditorData->AddPropertyBinding(Eval, TEXT("AttackerProfileComponent"), AnyMeleeCond, TEXT("ProfileComponent"));

		// 약공격 / 강공격 — 구조가 같아 람다로 묶었다
		auto BuildMeleeChild = [&](const TCHAR* StateName, const TCHAR* ProfileProperty,
		                           const FGameplayTag& AbilityTag, bool bIsHeavy) -> void
		{
			// 태그가 빈 State는 Activate Ability가 항상 실패하므로 만들지 않는다(26.10.20 Morgana HeavyAttack).
			if (!AbilityTag.IsValid())
			{
				UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] %s 어빌리티 태그가 비어 있어 State를 만들지 않습니다: %s"), StateName, *AssetName);
				return;
			}

			UStateTreeState& AttackState = MeleeParent.AddChildState(StateName);

			const FString ReservationSource = FString::Printf(TEXT("AttackerProfileComponent.%s"), ProfileProperty);

			// 진입 조건: 이 공격 종류의 토큰을 지금 잡을 수 있는가 (점유는 하지 않는다)
			TStateTreeEditorNode<FLeeStateTreeCondition_CanClaimAttackToken>& ClaimCond =
				AttackState.AddEnterCondition<FLeeStateTreeCondition_CanClaimAttackToken>();
			EditorData->AddPropertyBinding(Eval, TEXT("AttackTokenComponent"), ClaimCond, TEXT("TokenComponent"));
			EditorData->AddPropertyBinding(Eval, ReservationSource, ClaimCond, TEXT("Reservation"));

			// Utility: 마지막 사용 후 오래 지났을수록 높은 점수 → 같은 공격 연타를 억제한다
			TStateTreeEditorNode<FLeeConsideration_TimeSinceLastUse>& TimeConsideration =
				LeeAuthoring::AddConsideration<FLeeConsideration_TimeSinceLastUse>(AttackState);
			// 사용 기록은 ClaimAttackToken이 Reservation.QuotaTag로 남기므로 같은 태그로 조회해야 한다.
			// 예전에는 어빌리티 태그를 넣어서 기록을 못 찾고 항상 1.0이 나왔다(26.10.20 발견).
			// 2단계 중첩 경로 바인딩은 조용히 실패하는 문제가 있어(26.10.19) 원거리처럼 상수로 넣는다.
			TimeConsideration.GetInstanceData().AttackTag = bIsHeavy
				? MyTags::Souls::Attacker_Melee_Heavy
				: MyTags::Souls::Attacker_Melee_Light;
			EditorData->AddPropertyBinding(Eval, TEXT("Actor"), TimeConsideration, TEXT("RequesterPawn"));

			// 강공격만: 타겟이 그로기 등 취약 상태일 때 가중치를 올린다
			if (bIsHeavy && Config.TargetVulnerableTag.IsValid())
			{
				TStateTreeEditorNode<FLeeConsideration_TargetHasTag>& VulnerableConsideration =
					LeeAuthoring::AddConsideration<FLeeConsideration_TargetHasTag>(AttackState);
				VulnerableConsideration.GetInstanceData().TargetTag = Config.TargetVulnerableTag;
				VulnerableConsideration.GetInstanceData().ScoreWhenPresent = 1.f;
				VulnerableConsideration.GetInstanceData().ScoreWhenAbsent = 0.25f;
				EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), VulnerableConsideration, TEXT("TargetActor"));
			}

			// 실제 점유는 여기서 한 번만. 조건(가부 확인)과 예약(점유)을 분리해 TOCTOU를 피한다.
			TStateTreeEditorNode<FLeeStateTreeTask_ClaimAttackToken>& ClaimTask =
				AttackState.AddTask<FLeeStateTreeTask_ClaimAttackToken>();
			EditorData->AddPropertyBinding(Eval, TEXT("AttackTokenComponent"), ClaimTask, TEXT("TokenComponent"));
			EditorData->AddPropertyBinding(Eval, ReservationSource, ClaimTask, TEXT("Reservation"));

			TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& AbilityTask =
				AttackState.AddTask<FLeeStateTreeTask_ActivateAbility>();
			AbilityTask.GetInstanceData().AbilityTag = AbilityTag;

			AttackState.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted,
				EStateTreeTransitionType::GotoState, &Root);
			// 쿨타임 등으로 활성화에 실패하면 즉시 Root로 돌아가 같은 틱에 다시 실패하는 반복이 생긴다.
			// 원거리 State와 같은 짧은 지연을 둬서 그 사이클을 늦춘다(26.10.20).
			FStateTreeTransition& FailedTransition = AttackState.AddTransition(EStateTreeTransitionTrigger::OnStateFailed,
				EStateTreeTransitionType::GotoState, &Root);
			FailedTransition.bDelayTransition = true;
			FailedTransition.DelayDuration = 0.5f;
			FailedTransition.DelayRandomVariance = 0.2f;
		};

		BuildMeleeChild(TEXT("LightAttack"), TEXT("LightAttack"), Config.LightAttackAbilityTag, false);
		BuildMeleeChild(TEXT("HeavyAttack"), TEXT("HeavyAttack"), Config.HeavyAttackAbilityTag, true);
	}

	// 26.11.08 추가 - (방패 위주) 스태미나가 낮으면 가드한 채 크게 돌며 물러난다. Close 맨 앞에 둔다
	if (bShieldFocused)
	{
		UStateTreeState& Retreat = CloseState.AddChildState(TEXT("Retreat"));
		CloseState.Children.RemoveSingle(&Retreat);
		CloseState.Children.Insert(&Retreat, 0);

		TStateTreeEditorNode<FStateTreeCompareFloatCondition>& LowStamina =
			Retreat.AddEnterCondition<FStateTreeCompareFloatCondition>(EGenericAICheck::Less);
		LowStamina.GetInstanceData().Right = Config.RetreatStaminaRatio;
		EditorData->AddPropertyBinding(Eval, TEXT("SelfStaminaRatio"), LowStamina, TEXT("Left"));

		TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& GaitTask = Retreat.AddTask<FLeeStateTreeTask_SetMovementGait>();
		GaitTask.GetInstanceData().Gait = ELeeMovementGait::Walk;

		TStateTreeEditorNode<FLeeStateTreeTask_ShieldGuard>& ShieldTask = Retreat.AddTask<FLeeStateTreeTask_ShieldGuard>();
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), ShieldTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(Eval, TEXT("bShouldRefreshPerfect"), ShieldTask, TEXT("bShouldRefreshPerfect"));

		TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& StrafeTask = Retreat.AddTask<FLeeStateTreeTask_StrafeAroundTarget>();
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), StrafeTask, TEXT("TargetActor"));
		StrafeTask.GetInstanceData().StrafeRadius = 900.f;

		// 스태미나가 충분히(+0.2) 돌아오면 다시 판단한다
		FStateTreeTransition& Recovered = Retreat.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root);
		TStateTreeEditorNode<FStateTreeCompareFloatCondition>& RecoveredCond =
			Recovered.AddCondition<FStateTreeCompareFloatCondition>(EGenericAICheck::GreaterOrEqual);
		RecoveredCond.GetInstanceData().Right = Config.RetreatStaminaRatio + 0.2f;
		EditorData->AddPropertyBinding(Eval, TEXT("SelfStaminaRatio"), RecoveredCond, TEXT("Left"));
		Retreat.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
	}

	// 26.11.10 추가 - 자기 중심 AOE: 대상이 원 안에 있고 쿨다운이 아니면 근접 공격보다 먼저 쓴다 (Retreat가 있으면 그 다음)
	if (Config.AoeSelfAbilityTag.IsValid())
	{
		UStateTreeState& AoeState = CloseState.AddChildState(TEXT("AoeAttack"));
		CloseState.Children.RemoveSingle(&AoeState);
		CloseState.Children.Insert(&AoeState, bShieldFocused ? 1 : 0);

		if (Config.AoeSelfCooldownTag.IsValid())
		{
			TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& CooldownCond =
				AoeState.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
			CooldownCond.GetInstanceData().Tag = Config.AoeSelfCooldownTag;
			CooldownCond.GetInstanceData().bInvert = true;
		}

		TStateTreeEditorNode<FStateTreeCompareFloatCondition>& InRange =
			AoeState.AddEnterCondition<FStateTreeCompareFloatCondition>(EGenericAICheck::LessOrEqual);
		InRange.GetInstanceData().Right = Config.AoeSelfMaxDistance;
		EditorData->AddPropertyBinding(Eval, TEXT("DistanceToTarget"), InRange, TEXT("Left"));

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& AoeTask = AoeState.AddTask<FLeeStateTreeTask_ActivateAbility>();
		AoeTask.GetInstanceData().AbilityTag = Config.AoeSelfAbilityTag;

		AoeState.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		FStateTreeTransition& AoeFailed = AoeState.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		AoeFailed.bDelayTransition = true;
		AoeFailed.DelayDuration = 0.5f;
		AoeFailed.DelayRandomVariance = 0.2f;
	}

	// 근접 공격 유무와 상관없이 Close의 대기 행동은 항상 만든다.
	{
		// 토큰을 못 잡았을 때의 대기 행동. 가드 스트래핑을 먼저 두어
		// "붙어는 있는데 때리지 못하는" 구간이 무방비로 보이지 않게 한다.
		if (Config.bUseGuardStrafe)
		{
			UStateTreeState& GuardStrafe = CloseState.AddChildState(TEXT("GuardStrafe"));

			TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& GaitTask =
				GuardStrafe.AddTask<FLeeStateTreeTask_SetMovementGait>();
			GaitTask.GetInstanceData().Gait = ELeeMovementGait::Walk;

			// 26.11.08 수정 - 방패 위주면 시간으로 끝나지 않는 방패 가드(퍼펙트 갱신 포함)를 쓴다
			if (bShieldFocused)
			{
				TStateTreeEditorNode<FLeeStateTreeTask_ShieldGuard>& ShieldTask =
					GuardStrafe.AddTask<FLeeStateTreeTask_ShieldGuard>();
				EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), ShieldTask, TEXT("TargetActor"));
				EditorData->AddPropertyBinding(Eval, TEXT("bShouldRefreshPerfect"), ShieldTask, TEXT("bShouldRefreshPerfect"));
			}
			// 26.11.08 수정 - 마법 쉴드 Enemy는 가드 어빌리티가 없으므로 가드 유지 없이 스트레이프만 한다
			// (가드 유지 Task가 "Ability_Guard 매칭 0개"로 실패해 후퇴 스트레이프가 끊기던 문제)
			else if (Config.GuardStyle != ELeeEnemyGuardStyle::MagicShield)
			{
				TStateTreeEditorNode<FLeeStateTreeTask_MaintainGuard>& GuardTask =
					GuardStrafe.AddTask<FLeeStateTreeTask_MaintainGuard>();
				EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), GuardTask, TEXT("TargetActor"));
			}

			TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& StrafeTask =
				GuardStrafe.AddTask<FLeeStateTreeTask_StrafeAroundTarget>();
			EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), StrafeTask, TEXT("TargetActor"));
			// 원거리 아키타입이면 반경을 크게 줘서 "맴돌기"가 아니라 "물러나기"처럼 보이게 한다.
			if (Config.bCanRangedAttack)
			{
				StrafeTask.GetInstanceData().StrafeRadius = Config.RangedCloseRetreatRadius;
			}

			GuardStrafe.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted,
				EStateTreeTransitionType::GotoState, &Root);
		}

		UStateTreeState& PlainStrafe = CloseState.AddChildState(TEXT("Strafe"));
		{
			TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& GaitTask =
				PlainStrafe.AddTask<FLeeStateTreeTask_SetMovementGait>();
			GaitTask.GetInstanceData().Gait = ELeeMovementGait::Walk;

			TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& StrafeTask =
				PlainStrafe.AddTask<FLeeStateTreeTask_StrafeAroundTarget>();
			EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), StrafeTask, TEXT("TargetActor"));
			if (Config.bCanRangedAttack)
			{
				StrafeTask.GetInstanceData().StrafeRadius = Config.RangedCloseRetreatRadius;
			}

			PlainStrafe.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted,
				EStateTreeTransitionType::GotoState, &Root);
		}
	}

	// ---------------------------------------------------------------------
	// Mid / Far: 원거리 아키타입이면 사격을 먼저 시도하고, 아니면 접근한다
	// ---------------------------------------------------------------------
	auto BuildRangedState = [&](UStateTreeState& Parent) -> void
	{
		UStateTreeState& RangedState = Parent.AddChildState(TEXT("RangedAttack"));

		TStateTreeEditorNode<FLeeStateTreeCondition_CanClaimAttackToken>& ClaimCond =
			RangedState.AddEnterCondition<FLeeStateTreeCondition_CanClaimAttackToken>();
		EditorData->AddPropertyBinding(Eval, TEXT("AttackTokenComponent"), ClaimCond, TEXT("TokenComponent"));
		EditorData->AddPropertyBinding(Eval, TEXT("AttackerProfileComponent.RangedAttack"), ClaimCond, TEXT("Reservation"));

		// 재발사 간격 제어(R7) — 마지막 사용 후 RangedMinFireInterval이 지나기 전에는 진입하지 않는다.
		// 간격이 없으면 토큰만 잡히면 매 틱 연속 발사된다(26.10.19 발견).
		TStateTreeEditorNode<FLeeStateTreeCondition_TimeSinceLastUse>& IntervalCond =
			RangedState.AddEnterCondition<FLeeStateTreeCondition_TimeSinceLastUse>();
		EditorData->AddPropertyBinding(Eval, TEXT("Actor"), IntervalCond, TEXT("RequesterPawn"));
		// 2단계 중첩 경로("AttackerProfileComponent.RangedAttack.QuotaTag") 바인딩이 조용히 실패해서
		// AttackTag가 항상 빈 태그로 남는 문제가 있었다(26.10.19 발견 — 간격 제어가 완전히 무효화됨).
		// 원거리 Quota 태그는 어차피 전역 고정값이라 직접 상수로 넣는다.
		IntervalCond.GetInstanceData().AttackTag = MyTags::Souls::Attacker_Ranged;
		IntervalCond.GetInstanceData().MinSeconds = Config.RangedMinFireInterval;

		// GA 쿨타임 중에는 진입하지 않는다(26.10.21). 이게 없으면 쿨타임이 RangedMinFireInterval보다 길 때
		// 진입 → GA 활성화 실패 → 0.5초 정지가 반복되고, 그동안 Reposition으로 넘어가지 못한다.
		if (Config.RangedCooldownTag.IsValid())
		{
			TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& CooldownCond =
				RangedState.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
			CooldownCond.GetInstanceData().Tag = Config.RangedCooldownTag;
			CooldownCond.GetInstanceData().bInvert = true;
		}

		TStateTreeEditorNode<FLeeStateTreeTask_ClaimAttackToken>& ClaimTask =
			RangedState.AddTask<FLeeStateTreeTask_ClaimAttackToken>();
		EditorData->AddPropertyBinding(Eval, TEXT("AttackTokenComponent"), ClaimTask, TEXT("TokenComponent"));
		EditorData->AddPropertyBinding(Eval, TEXT("AttackerProfileComponent.RangedAttack"), ClaimTask, TEXT("Reservation"));

		// 사격 전 정면 정렬. 정렬이 끝나야 다음 Task가 의미 있는 방향으로 쏜다.
		TStateTreeEditorNode<FLeeStateTreeTask_FaceTarget>& FaceTask =
			RangedState.AddTask<FLeeStateTreeTask_FaceTarget>();
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), FaceTask, TEXT("TargetActor"));

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& AbilityTask =
			RangedState.AddTask<FLeeStateTreeTask_ActivateAbility>();
		AbilityTask.GetInstanceData().AbilityTag = Config.RangedAttackAbilityTag;

		RangedState.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState, &Root);

		// 실패 즉시 Root로 돌아가면 같은 틱에 RangedAttack을 다시 골라 매 틱 재시도하게 된다.
		// FaceTarget이 매 틱 Focus를 설정했다가(진입) 바로 해제(이탈)하는 게 반복돼
		// 회전이 끊기는 것처럼 보인다(26.10.19 발견). 짧은 지연을 둬서 그 사이클을 늦춘다.
		FStateTreeTransition& FailedTransition = RangedState.AddTransition(
			EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		FailedTransition.bDelayTransition = true;
		FailedTransition.DelayDuration = 0.5f;
		FailedTransition.DelayRandomVariance = 0.2f;
	};

	// 원거리 공격을 못 쓰는 동안(쿨타임/토큰 없음) EQS가 고른 지점으로 걸어서 자리를 옮긴다(26.10.21).
	// 이게 없으면 Approach가 "이미 사거리 안"이라 즉시 성공 → Root → Approach…를 반복해 제자리에 서 있었다.
	auto BuildRepositionState = [&](UStateTreeState& Parent) -> void
	{
		UStateTreeState& Reposition = Parent.AddChildState(TEXT("Reposition"));

		TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& GaitTask =
			Reposition.AddTask<FLeeStateTreeTask_SetMovementGait>();
		GaitTask.GetInstanceData().Gait = ELeeMovementGait::Walk;

		TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& MoveTask =
			Reposition.AddTask<FLeeStateTreeTask_MoveToEQSLocation>();
		MoveTask.GetInstanceData().QueryTemplate = Config.RangedRepositionQuery;
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), MoveTask, TEXT("TargetActor"));

		Reposition.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState, &Root);
		// EQS 결과가 없으면 즉시 실패한다. 바로 Root로 가면 같은 틱에 다시 골라 매 틱 EQS를 돌리게 되므로 지연을 둔다.
		FStateTreeTransition& FailedTransition = Reposition.AddTransition(
			EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		FailedTransition.bDelayTransition = true;
		FailedTransition.DelayDuration = 0.5f;
		FailedTransition.DelayRandomVariance = 0.2f;
	};

	auto BuildApproachState = [&](UStateTreeState& Parent, ELeeMovementGait Gait, const TCHAR* AcceptanceRadiusSourceProperty, bool bWithShieldGuard) -> void
	{
		UStateTreeState& Approach = Parent.AddChildState(TEXT("Approach"));

		// 26.11.08 추가 - 방패 위주: 가드를 든 채 걸어서 접근한다
		if (bWithShieldGuard)
		{
			Gait = ELeeMovementGait::Walk;
			TStateTreeEditorNode<FLeeStateTreeTask_ShieldGuard>& ShieldTask = Approach.AddTask<FLeeStateTreeTask_ShieldGuard>();
			EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), ShieldTask, TEXT("TargetActor"));
			EditorData->AddPropertyBinding(Eval, TEXT("bShouldRefreshPerfect"), ShieldTask, TEXT("bShouldRefreshPerfect"));
		}

		TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& GaitTask =
			Approach.AddTask<FLeeStateTreeTask_SetMovementGait>();
		GaitTask.GetInstanceData().Gait = Gait;

		TStateTreeEditorNode<FStateTreeMoveToTask>& MoveTask = Approach.AddTask<FStateTreeMoveToTask>();
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), MoveTask, TEXT("TargetActor"));
		// 원거리 아키타입이면 플레이어 바로 앞까지 붙지 않고, 자신의 공격범위 경계(가장 먼 지점)에서 멈춘다.
		// Evaluator("Lee Combat Context") 노드의 CloseExitDistance/FarExitDistance 값을 그대로 바인딩하므로,
		// StateTree 에디터에서 그 노드를 선택해 숫자만 바꾸면 코드 수정 없이 바로 반영된다(26.10.20).
		if (AcceptanceRadiusSourceProperty)
		{
			EditorData->AddPropertyBinding(Eval, AcceptanceRadiusSourceProperty, MoveTask, TEXT("AcceptableRadius"));
		}

		Approach.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState, &Root);
		Approach.AddTransition(EStateTreeTransitionTrigger::OnStateFailed,
			EStateTreeTransitionType::GotoState, &Root);

		// 26.11.12 추가 - 추격 중 거리 구간이 바뀌면 다시 고른다 (없으면 처음 구간의 걷기/뛰기가 도착할 때까지 유지됨)
		const bool bIsMidApproach = (&Parent == &MidState);
		LeeAuthoring::AddTierChangeTransition(*EditorData, Approach, Root, Eval, bIsMidApproach ? TEXT("bIsFarTier") : TEXT("bIsMidTier"));
		LeeAuthoring::AddTierChangeTransition(*EditorData, Approach, Root, Eval, TEXT("bIsCloseTier"));
	};

	// 26.11.10 추가 - 대상 발밑 AOE: 쿨다운이 아니면 투사체보다 먼저 쓴다 (쿨다운이 더 길어 투사체와 번갈아 나온다)
	auto BuildAoeTargetState = [&](UStateTreeState& Parent) -> void
	{
		UStateTreeState& AoeState = Parent.AddChildState(TEXT("AoeTargetAttack"));

		if (Config.AoeTargetCooldownTag.IsValid())
		{
			TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& CooldownCond =
				AoeState.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
			CooldownCond.GetInstanceData().Tag = Config.AoeTargetCooldownTag;
			CooldownCond.GetInstanceData().bInvert = true;
		}

		// 대상을 바라보게 하면서 AI Focus를 건다 — 어빌리티가 Focus 대상의 발밑에 원을 깐다
		TStateTreeEditorNode<FLeeStateTreeTask_FaceTarget>& FaceTask = AoeState.AddTask<FLeeStateTreeTask_FaceTarget>();
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), FaceTask, TEXT("TargetActor"));

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& AoeTask = AoeState.AddTask<FLeeStateTreeTask_ActivateAbility>();
		AoeTask.GetInstanceData().AbilityTag = Config.AoeTargetAbilityTag;

		AoeState.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		FStateTreeTransition& AoeFailed = AoeState.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		AoeFailed.bDelayTransition = true;
		AoeFailed.DelayDuration = 0.5f;
		AoeFailed.DelayRandomVariance = 0.2f;
	};

	if (Config.AoeTargetAbilityTag.IsValid())
	{
		BuildAoeTargetState(MidState);
		BuildAoeTargetState(FarState);
	}

	if (Config.bCanRangedAttack)
	{
		BuildRangedState(MidState);
		BuildRangedState(FarState);

		// 순서 선택이므로 RangedAttack이 막히면 Reposition, EQS가 없으면 기존처럼 Approach로 넘어간다
		if (Config.RangedRepositionQuery)
		{
			BuildRepositionState(MidState);
			BuildRepositionState(FarState);
		}
	}
	// 중거리는 걷기로 간격을 좁히고, 원거리는 달려서 붙는다.
	// 원거리 아키타입의 접근은 공격범위 경계(플레이어에게는 가장 먼 지점)에서 멈춘다 —
	// 그렇지 않으면 MoveTo 기본 동작대로 거의 붙을 때까지 다가가버린다(26.10.20 발견).
	// Mid의 Approach는 "쿨다운 등으로 원거리 공격을 못 쓸 때"의 대체 행동인데, 원거리 아키타입이면
	// 여기도 거리 제한이 없으면 결국 근접 거리까지 계속 걸어가 버린다(26.10.20 발견).
	BuildApproachState(MidState, ELeeMovementGait::Walk, Config.bCanRangedAttack ? TEXT("CloseExitDistance") : nullptr, bShieldFocused);
	BuildApproachState(FarState, ELeeMovementGait::Run, Config.bCanRangedAttack ? TEXT("FarExitDistance") : nullptr, false);

	// 26.11.08 추가 - 이동·대기 중에도 플레이어 공격을 감지하면 바로 반응 가드로 넘어간다 (보스 AddReactiveGuard와 같은 방식)
	if (ReactiveGuardState)
	{
		for (UStateTreeState* Tier : { &CloseState, &MidState })
		{
			for (UStateTreeState* Child : Tier->Children)
			{
				const bool bIsMoveState = Child && Child->Tasks.ContainsByPredicate([](const FStateTreeEditorNode& Node)
				{
					const UScriptStruct* Type = Node.Node.GetScriptStruct();
					return Type == FLeeStateTreeTask_StrafeAroundTarget::StaticStruct()
						|| Type == FStateTreeMoveToTask::StaticStruct();
				});
				if (!bIsMoveState)
				{
					continue;
				}

				FStateTreeTransition& ToGuard = Child->AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, ReactiveGuardState);
				ToGuard.Priority = EStateTreeTransitionPriority::High;
				TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithGuard>& Cond =
					ToGuard.AddCondition<FLeeStateTreeCondition_CanReactWithGuard>();
				EditorData->AddPropertyBinding(Eval, TEXT("bShouldGuardNow"), Cond, TEXT("bShouldGuardNow"));
				EditorData->AddPropertyBinding(Eval, TEXT("bIsTargetInFront"), Cond, TEXT("bIsTargetInFront"));
			}
		}
	}

	// ---------------------------------------------------------------------
	// Idle: 타겟이 없어 Close/Mid/Far 중 아무 티어도 진입 조건을 만족 못할 때의 fallback.
	// 진입 조건을 두지 않아 Root가 앞의 세 티어를 모두 거부했을 때만 선택된다(순서 선택이므로 항상 마지막).
	// 이게 없으면 Root가 선택할 자식을 못 찾아 트리 전체가 즉시 Failed로 끝난다(26.10.19 R8).
	// ---------------------------------------------------------------------
	{
		UStateTreeState& IdleState = Root.AddChildState(TEXT("Idle"));

		// SetMovementGait은 생성자에서 bConsideredForCompletion=false이므로 완료 판정 없이 계속 Running을 유지한다.
		// Root는 매 틱 Close/Mid/Far의 진입 조건을 다시 평가하므로, 타겟이 잡혀 티어가 유효해지면
		// 별도 이벤트 전이 없이도 자동으로 그쪽으로 재선택된다.
		TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& IdleGaitTask =
			IdleState.AddTask<FLeeStateTreeTask_SetMovementGait>();
		IdleGaitTask.GetInstanceData().Gait = ELeeMovementGait::Walk;

		// Idle의 Task는 절대 완료되지 않으므로(SetMovementGait), OnStateCompleted/Failed 전이로는
		// 영원히 빠져나올 수 없다. 타겟이 생겨 티어 중 하나라도 켜지면 매 틱 다시 확인해서
		// Root로 돌아가 재선택이 일어나게 한다(26.10.19 발견 — 세션 시작 시 타겟이 없어 Idle로
		// 들어간 뒤, 나중에 타겟이 생겨도 영원히 Idle에 머무르던 버그).
		auto AddTierExitTransition = [&](const TCHAR* TierProperty)
		{
			FStateTreeTransition& Transition = IdleState.AddTransition(
				EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root);
			TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Cond =
				Transition.AddCondition<FStateTreeCompareBoolCondition>();
			Cond.GetInstanceData().bRight = true;
			EditorData->AddPropertyBinding(Eval, TierProperty, Cond, TEXT("bLeft"));
		};
		AddTierExitTransition(TEXT("bIsCloseTier"));
		AddTierExitTransition(TEXT("bIsMidTier"));
		AddTierExitTransition(TEXT("bIsFarTier"));
	}

	// --- 컴파일 ---
	// 컴파일을 빼먹으면 에셋은 만들어지지만 런타임 데이터가 비어 AI가 전혀 움직이지 않는다.
	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] StateTree 컴파일 실패: %s"), *AssetName);
		return nullptr;
	}

	// --- 저장 ---
	FAssetRegistryModule::AssetCreated(StateTree);
	Package->MarkPackageDirty();

	const FString FileName = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] 패키지 저장 실패: %s"), *FileName);
		return nullptr;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] StateTree 생성 완료: %s"), *PackageName);
	return StateTree;
}

#pragma region 26.10.21 추가 - 원거리 재배치용 EQS 자동 생성
namespace LeeAuthoring
{
	/** EQS 노드(Generator/Test)에 선언된 속성만 "이름 = 값" 형태로 이어 붙인다 (UObject 기본 속성 제외) */
	FString DescribeEnvQueryNode(const UObject* Node)
	{
		FString Out = FString::Printf(TEXT("  [%s] %s\n"), *Node->GetClass()->GetName(), *Node->GetName());
		for (TFieldIterator<FProperty> It(Node->GetClass()); It; ++It)
		{
			if (!It->GetOwnerClass() || !It->GetOwnerClass()->IsChildOf(UEnvQueryNode::StaticClass()))
			{
				continue;
			}
			FString Value;
			It->ExportText_InContainer(0, Value, Node, Node, const_cast<UObject*>(Node), PPF_None);
			Out += FString::Printf(TEXT("      %s = %s\n"), *It->GetName(), *Value);
		}
		return Out;
	}
}

// EQS의 모든 Option/Generator/Test 설정을 문자열로 만들어 로그에 출력한다
FString ULeeStateTreeAuthoringLibrary::DescribeEnvQuery(UEnvQuery* Query)
{
	if (!Query)
	{
		return TEXT("Query가 비어 있습니다.");
	}

	FString Out = FString::Printf(TEXT("EQS %s\n"), *Query->GetPathName());
	for (int32 OptionIndex = 0; OptionIndex < Query->GetOptions().Num(); ++OptionIndex)
	{
		const UEnvQueryOption* Option = Query->GetOptions()[OptionIndex];
		if (!Option)
		{
			continue;
		}
		Out += FString::Printf(TEXT(" Option %d\n"), OptionIndex);
		if (Option->Generator)
		{
			Out += LeeAuthoring::DescribeEnvQueryNode(Option->Generator);
		}
		for (const UEnvQueryTest* Test : Option->Tests)
		{
			if (Test)
			{
				Out += LeeAuthoring::DescribeEnvQueryNode(Test);
			}
		}
	}

	UE_LOG(LogTemp, Display, TEXT("[LeeAuthoring] %s"), *Out);
	return Out;
}

// 원거리 재배치 EQS에 "최소 이동거리" + "공격 대상 시야" 필터를 추가하고 저장한다 (이미 있으면 건너뜀)
bool ULeeStateTreeAuthoringLibrary::AddRangedRepositionFilters(UEnvQuery* Query, float MinMoveDistance, float SightHeightOffset)
{
	if (!Query || Query->GetOptions().IsEmpty() || !Query->GetOptions()[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] EQS가 비어 있습니다."));
		return false;
	}

	UEnvQueryOption* Option = Query->GetOptionsMutable()[0];
	const UEnvQueryGenerator_OnCircle* Circle = Cast<UEnvQueryGenerator_OnCircle>(Option->Generator);
	if (!Circle)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] Generator가 Points: Circle이 아닙니다: %s"), *Query->GetName());
		return false;
	}

	// 같은 필터가 이미 있는지 확인 — 여러 번 실행해도 중복으로 쌓이지 않게
	bool bHasMinMoveFilter = false;
	bool bHasSightFilter = false;
	for (const UEnvQueryTest* Test : Option->Tests)
	{
		if (const UEnvQueryTest_Distance* Distance = Cast<UEnvQueryTest_Distance>(Test))
		{
			bHasMinMoveFilter |= Distance->DistanceTo == UEnvQueryContext_Querier::StaticClass()
				&& Distance->TestPurpose != EEnvTestPurpose::Score
				&& Distance->FilterType == EEnvTestFilterType::Minimum;
		}
		bHasSightFilter |= Test && Test->IsA<UEnvQueryTest_Trace>();
	}

	Query->Modify();

	// 1) 현재 위치에서 너무 가까운 지점 제외 (Filter Only) — 이게 없으면 제자리 근처가 뽑혀 거의 안 움직인다
	if (!bHasMinMoveFilter)
	{
		UEnvQueryTest_Distance* MinMoveTest = NewObject<UEnvQueryTest_Distance>(Option, NAME_None, RF_Transactional);
		MinMoveTest->TestMode = EEnvTestDistance::Distance2D;
		MinMoveTest->DistanceTo = UEnvQueryContext_Querier::StaticClass();
		MinMoveTest->TestPurpose = EEnvTestPurpose::Filter;
		MinMoveTest->FilterType = EEnvTestFilterType::Minimum;
		MinMoveTest->FloatValueMin.DefaultValue = MinMoveDistance;
		MinMoveTest->TestComment = TEXT("현재 위치에서 최소 이만큼 떨어진 지점만 (반드시 자리를 옮기게)");
		Option->Tests.Add(MinMoveTest);
	}

	// 2) 원 중심(공격 대상)까지 시야가 막힌 지점 제외 — BoolValue=false: "막히지 않은(Hit 없음)" 지점만 통과.
	//    지점은 바닥 높이라 낮은 턱에도 막히므로 SightHeightOffset만큼 올려서 검사한다. 대상 자신은 엔진이 Trace에서 무시한다.
	if (!bHasSightFilter)
	{
		UEnvQueryTest_Trace* SightTest = NewObject<UEnvQueryTest_Trace>(Option, NAME_None, RF_Transactional);
		SightTest->Context = Circle->CircleCenter;
		SightTest->TestPurpose = EEnvTestPurpose::Filter;
		SightTest->BoolValue.DefaultValue = false;
		SightTest->ItemHeightOffset.DefaultValue = SightHeightOffset;
		SightTest->TestComment = TEXT("공격 대상까지 시야가 열린 지점만 (다음 사격 가능)");
		Option->Tests.Add(SightTest);
	}

	// 테스트 실행 순서 번호를 배열 순서대로 다시 매긴다 (에디터 그래프 저장 시와 같은 규칙)
	for (int32 Index = 0; Index < Option->Tests.Num(); ++Index)
	{
		if (Option->Tests[Index])
		{
			Option->Tests[Index]->TestOrder = Index;
		}
	}

	UPackage* Package = Query->GetOutermost();
	Package->MarkPackageDirty();

	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, Query, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] 패키지 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] 원거리 재배치 필터 적용 완료 (최소이동 %s, 시야 %s): %s"),
		bHasMinMoveFilter ? TEXT("기존 유지") : TEXT("추가"), bHasSightFilter ? TEXT("기존 유지") : TEXT("추가"), *Package->GetName());
	return true;
}
#pragma endregion

#pragma region 26.11.12 추가 - 기존 트리의 Idle 아래에 순찰 붙이기
// Root/Idle 아래에 PatrolMove(BP 순찰 태스크 + MoveTo) ↔ PatrolWait(Delay) 순환 상태를 붙이고 컴파일·저장한다
bool ULeeStateTreeAuthoringLibrary::AddIdlePatrol(UStateTree* StateTree, TSubclassOf<UStateTreeTaskBlueprintBase> PatrolTaskClass, FName PatrolTag, float WaitSeconds)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || !PatrolTaskClass || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddIdlePatrol: StateTree 또는 순찰 태스크 클래스가 비어 있습니다."));
		return false;
	}

	// Root 바로 아래의 Idle 상태를 찾는다 (BuildEnemyCombatStateTree가 만든 구조)
	UStateTreeState* IdleState = nullptr;
	for (UStateTreeState* Child : EditorData->SubTrees[0]->Children)
	{
		if (Child && Child->Name == TEXT("Idle"))
		{
			IdleState = Child;
			break;
		}
	}
	if (!IdleState)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddIdlePatrol: Idle 상태가 없습니다: %s"), *StateTree->GetName());
		return false;
	}
	if (!IdleState->Children.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] AddIdlePatrol: Idle에 이미 자식 상태가 있어 건너뜁니다: %s"), *StateTree->GetName());
		return false;
	}

	StateTree->Modify();
	EditorData->Modify();
	IdleState->Modify();
	IdleState->SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;

	// --- PatrolMove: BP 태스크가 NextPatrolLocation을 계산 → MoveTo가 그 위치로 이동 ---
	UStateTreeState& MoveState = IdleState->AddChildState(TEXT("PatrolMove"));

	// BP 태스크는 AddTask<T>로 만들 수 없어(인스턴스가 UObject) 에디터가 하는 방식대로 직접 채운다
	FStateTreeEditorNode& PatrolNode = MoveState.Tasks.AddDefaulted_GetRef();
	PatrolNode.ID = FGuid::NewGuid();
	PatrolNode.Node.InitializeAs<FStateTreeBlueprintTaskWrapper>();
	PatrolNode.Node.GetMutable<FStateTreeBlueprintTaskWrapper>().TaskClass = PatrolTaskClass;
	PatrolNode.InstanceObject = NewObject<UObject>(EditorData, PatrolTaskClass.Get(), NAME_None, RF_Transactional);
	if (const FNameProperty* TagProperty = FindFProperty<FNameProperty>(PatrolTaskClass.Get(), TEXT("PatrolTag")))
	{
		TagProperty->SetPropertyValue_InContainer(PatrolNode.InstanceObject, PatrolTag);
	}

	TStateTreeEditorNode<FStateTreeMoveToTask>& MoveTask = MoveState.AddTask<FStateTreeMoveToTask>();
	EditorData->AddPropertyBinding(PatrolNode, TEXT("NextPatrolLocation"), MoveTask, TEXT("Destination"));

	// --- PatrolWait: 순찰 지점에서 WaitSeconds 동안 서 있는다 ---
	// 엔진 Delay 태스크는 비공개 헤더라 쓸 수 없어서, 끝나지 않는 걷기 속도 태스크 + "지연 OnTick 전이"로 대기를 만든다
	UStateTreeState& WaitState = IdleState->AddChildState(TEXT("PatrolWait"));
	TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& WaitGaitTask = WaitState.AddTask<FLeeStateTreeTask_SetMovementGait>();
	WaitGaitTask.GetInstanceData().Gait = ELeeMovementGait::Walk;
	FStateTreeTransition& WaitDone = WaitState.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &MoveState);
	WaitDone.bDelayTransition = true;
	WaitDone.DelayDuration = WaitSeconds;

	// 이동이 끝나거나 길을 못 찾아도 대기로 (완료가 Root까지 올라가 트리가 끝나는 것을 막음)
	MoveState.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &WaitState);
	MoveState.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &WaitState);

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddIdlePatrol: 컴파일 실패: %s"), *StateTree->GetName());
		return false;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddIdlePatrol: 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddIdlePatrol 완료 (태그 %s, 대기 %.1f초): %s"), *PatrolTag.ToString(), WaitSeconds, *Package->GetName());
	return true;
}

// Mid/Approach, Far/Approach에 거리 구간 변경 전이를 붙이고 컴파일·저장한다 (이미 있으면 건너뜀)
int32 ULeeStateTreeAuthoringLibrary::AddApproachTierTransitions(UStateTree* StateTree)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddApproachTierTransitions: StateTree가 비어 있습니다."));
		return -1;
	}

	// 거리 구간 플래그를 내보내는 전투 컨텍스트 Evaluator를 찾는다
	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddApproachTierTransitions: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return -1;
	}

	UStateTreeState& Root = *EditorData->SubTrees[0];
	StateTree->Modify();
	EditorData->Modify();

	int32 PatchedCount = 0;
	for (UStateTreeState* Tier : Root.Children)
	{
		const bool bIsMid = Tier && Tier->Name == TEXT("Mid");
		const bool bIsFar = Tier && Tier->Name == TEXT("Far");
		if (!bIsMid && !bIsFar)
		{
			continue;
		}

		for (UStateTreeState* Child : Tier->Children)
		{
			if (!Child || Child->Name != TEXT("Approach"))
			{
				continue;
			}

			// 이미 거리 구간 전이(OnTick + 비교 조건 → Root)가 있으면 중복으로 붙이지 않는다
			const bool bAlreadyPatched = Child->Transitions.ContainsByPredicate([](const FStateTreeTransition& Transition)
			{
				return Transition.Trigger == EStateTreeTransitionTrigger::OnTick
					&& Transition.Conditions.ContainsByPredicate([](const FStateTreeEditorNode& Cond)
					{
						return Cond.Node.GetScriptStruct() == FStateTreeCompareBoolCondition::StaticStruct();
					});
			});
			if (bAlreadyPatched)
			{
				continue;
			}

			Child->Modify();
			LeeAuthoring::AddTierChangeTransition(*EditorData, *Child, Root, *EvalNode, bIsMid ? TEXT("bIsFarTier") : TEXT("bIsMidTier"));
			LeeAuthoring::AddTierChangeTransition(*EditorData, *Child, Root, *EvalNode, TEXT("bIsCloseTier"));
			++PatchedCount;
		}
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddApproachTierTransitions: 컴파일 실패: %s"), *StateTree->GetName());
		return -1;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddApproachTierTransitions: 저장 실패: %s"), *FileName);
		return -1;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddApproachTierTransitions 완료 (상태 %d개): %s"), PatchedCount, *Package->GetName());
	return PatchedCount;
}
#pragma endregion

#pragma region 26.11.13 추가 - 가드 스트레이프 뒤 제자리 대기(Hold)
// Close/GuardStrafe를 "한 방향으로 한 번 이동"으로 바꾸고, 끝나면 Hold(가드/Idle 랜덤 대기)로 가게 한 뒤 컴파일·저장한다
bool ULeeStateTreeAuthoringLibrary::AddGuardStrafeHold(UStateTree* StateTree, float MoveMinSeconds, float MoveMaxSeconds,
	float HoldSeconds, float HoldVariance)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddGuardStrafeHold: StateTree가 비어 있습니다."));
		return false;
	}

	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddGuardStrafeHold: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	// Root 아래에서 Close와 Reactive Guard를, Close 아래에서 GuardStrafe를 찾는다 (BuildEnemyCombatStateTree가 만든 구조)
	UStateTreeState& Root = *EditorData->SubTrees[0];
	UStateTreeState* CloseState = nullptr;
	UStateTreeState* ReactiveGuardState = nullptr;
	for (UStateTreeState* Child : Root.Children)
	{
		if (Child && Child->Name == TEXT("Close"))
		{
			CloseState = Child;
		}
		else if (Child && Child->Name == TEXT("Reactive Guard"))
		{
			ReactiveGuardState = Child;
		}
	}
	UStateTreeState* GuardStrafe = nullptr;
	if (CloseState)
	{
		for (UStateTreeState* Child : CloseState->Children)
		{
			if (Child && Child->Name == TEXT("GuardStrafe"))
			{
				GuardStrafe = Child;
			}
			else if (Child && Child->Name == TEXT("Hold"))
			{
				UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] AddGuardStrafeHold: 이미 Hold 상태가 있어 건너뜁니다: %s"), *StateTree->GetName());
				return false;
			}
		}
	}
	if (!GuardStrafe)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddGuardStrafeHold: Close/GuardStrafe 상태가 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	StateTree->Modify();
	EditorData->Modify();
	CloseState->Modify();
	GuardStrafe->Modify();

	// --- 1) GuardStrafe: 짧게, 한 방향으로만 이동 ---
	for (FStateTreeEditorNode& TaskNode : GuardStrafe->Tasks)
	{
		if (FLeeStrafeAroundTargetInstanceData* StrafeData = TaskNode.Instance.GetMutablePtr<FLeeStrafeAroundTargetInstanceData>())
		{
			StrafeData->MinDuration = MoveMinSeconds;
			StrafeData->MaxDuration = MoveMaxSeconds;
			// 방향 전환 주기를 이동 시간보다 훨씬 길게 → 이동 도중 좌우로 바뀌지 않는다
			StrafeData->DirectionChangeInterval = FMath::Max(MoveMaxSeconds * 10.f, 30.f);
		}
	}

	// --- 2) Hold: 자식 중 하나를 무작위로 골라 제자리 대기 ---
	UStateTreeState& Hold = CloseState->AddChildState(TEXT("Hold"));
	Hold.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandom;

	// HoldGuard: 방패를 든 채 플레이어를 바라본다 (방패 가드 Task는 스스로 끝나지 않음)
	UStateTreeState& HoldGuard = Hold.AddChildState(TEXT("HoldGuard"));
	{
		TStateTreeEditorNode<FLeeStateTreeTask_ShieldGuard>& ShieldTask = HoldGuard.AddTask<FLeeStateTreeTask_ShieldGuard>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), ShieldTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bShouldRefreshPerfect"), ShieldTask, TEXT("bShouldRefreshPerfect"));

		TStateTreeEditorNode<FLeeStateTreeTask_FaceTarget>& FaceTask = HoldGuard.AddTask<FLeeStateTreeTask_FaceTarget>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), FaceTask, TEXT("TargetActor"));
	}

	// HoldIdle: 가드를 내리고 플레이어만 바라본다 (바라보기 Task는 완료 판정에서 제외되어 계속 유지)
	UStateTreeState& HoldIdle = Hold.AddChildState(TEXT("HoldIdle"));
	{
		TStateTreeEditorNode<FLeeStateTreeTask_FaceTarget>& FaceTask = HoldIdle.AddTask<FLeeStateTreeTask_FaceTarget>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), FaceTask, TEXT("TargetActor"));
	}

	// Hold 전이 (부모에 두면 어느 자식이 선택돼도 같이 적용된다)
	// - 공격 감지 → Reactive Guard (다른 이동 상태와 같은 조건, High 우선순위)
	if (ReactiveGuardState)
	{
		FStateTreeTransition& ToGuard = Hold.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, ReactiveGuardState);
		ToGuard.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithGuard>& Cond = ToGuard.AddCondition<FLeeStateTreeCondition_CanReactWithGuard>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bShouldGuardNow"), Cond, TEXT("bShouldGuardNow"));
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bIsTargetInFront"), Cond, TEXT("bIsTargetInFront"));
	}
	// - 플레이어가 멀어지면 대기를 끊고 다시 고른다
	LeeAuthoring::AddTierChangeTransition(*EditorData, Hold, Root, *EvalNode, TEXT("bIsMidTier"));
	LeeAuthoring::AddTierChangeTransition(*EditorData, Hold, Root, *EvalNode, TEXT("bIsFarTier"));
	// - HoldSeconds ± HoldVariance 뒤 Root (엔진 Delay 태스크 대신 지연 전이 — AddIdlePatrol과 같은 방식)
	FStateTreeTransition& HoldDone = Hold.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root);
	HoldDone.bDelayTransition = true;
	HoldDone.DelayDuration = HoldSeconds;
	HoldDone.DelayRandomVariance = HoldVariance;

	// --- 3) GuardStrafe가 끝나면 Root 대신 Hold로 ---
	for (FStateTreeTransition& Transition : GuardStrafe->Transitions)
	{
		if (Transition.Trigger == EStateTreeTransitionTrigger::OnStateCompleted)
		{
			Transition.State = Hold.GetLinkToState();
		}
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddGuardStrafeHold: 컴파일 실패: %s"), *StateTree->GetName());
		return false;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddGuardStrafeHold: 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddGuardStrafeHold 완료 (이동 %.1f~%.1f초, 대기 %.1f±%.1f초): %s"),
		MoveMinSeconds, MoveMaxSeconds, HoldSeconds, HoldVariance, *Package->GetName());
	return true;
}

// Close/Retreat도 "한 번 물러나기 → Hold"로 바꾸고, Hold 전이를 스태미나 기준으로 다시 구성한 뒤 컴파일·저장한다
bool ULeeStateTreeAuthoringLibrary::AddRetreatHold(UStateTree* StateTree, float RetreatRadius, float MoveMinSeconds, float MoveMaxSeconds,
	float HoldSeconds, float HoldVariance)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRetreatHold: StateTree가 비어 있습니다."));
		return false;
	}

	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRetreatHold: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	// Root 아래 Close·Reactive Guard, Close 아래 Retreat·Hold를 찾는다
	UStateTreeState& Root = *EditorData->SubTrees[0];
	UStateTreeState* CloseState = nullptr;
	UStateTreeState* ReactiveGuardState = nullptr;
	for (UStateTreeState* Child : Root.Children)
	{
		if (Child && Child->Name == TEXT("Close"))
		{
			CloseState = Child;
		}
		else if (Child && Child->Name == TEXT("Reactive Guard"))
		{
			ReactiveGuardState = Child;
		}
	}
	UStateTreeState* Retreat = nullptr;
	UStateTreeState* Hold = nullptr;
	if (CloseState)
	{
		for (UStateTreeState* Child : CloseState->Children)
		{
			if (Child && Child->Name == TEXT("Retreat"))
			{
				Retreat = Child;
			}
			else if (Child && Child->Name == TEXT("Hold"))
			{
				Hold = Child;
			}
		}
	}
	if (!Retreat || !Hold)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRetreatHold: Close/Retreat 또는 Close/Hold가 없습니다 (AddGuardStrafeHold 먼저 실행): %s"),
			*StateTree->GetName());
		return false;
	}

	// Retreat 진입 조건(스태미나 비율 < 기준값)의 기준값을 그대로 Hold 종료 조건에 쓴다
	float MinStaminaRatio = 0.3f;
	for (FStateTreeEditorNode& Cond : Retreat->EnterConditions)
	{
		if (const FStateTreeCompareFloatConditionInstanceData* FloatData = Cond.Instance.GetPtr<FStateTreeCompareFloatConditionInstanceData>())
		{
			MinStaminaRatio = static_cast<float>(FloatData->Right);
		}
	}

	StateTree->Modify();
	EditorData->Modify();
	Retreat->Modify();
	Hold->Modify();

	// --- 1) Retreat: 가까운 거리로, 한 방향으로 한 번만 물러난다 ---
	for (FStateTreeEditorNode& TaskNode : Retreat->Tasks)
	{
		if (FLeeStrafeAroundTargetInstanceData* StrafeData = TaskNode.Instance.GetMutablePtr<FLeeStrafeAroundTargetInstanceData>())
		{
			StrafeData->StrafeRadius = RetreatRadius;
			StrafeData->MinDuration = MoveMinSeconds;
			StrafeData->MaxDuration = MoveMaxSeconds;
			StrafeData->DirectionChangeInterval = FMath::Max(MoveMaxSeconds * 10.f, 30.f);
		}
	}
	for (FStateTreeTransition& Transition : Retreat->Transitions)
	{
		if (Transition.Trigger == EStateTreeTransitionTrigger::OnStateCompleted)
		{
			Transition.State = Hold->GetLinkToState();
		}
	}

	// --- 2) Hold 전이를 다시 구성 ---
	Hold->Transitions.Reset();

	// 공격 감지 → Reactive Guard (High)
	if (ReactiveGuardState)
	{
		FStateTreeTransition& ToGuard = Hold->AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, ReactiveGuardState);
		ToGuard.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithGuard>& Cond = ToGuard.AddCondition<FLeeStateTreeCondition_CanReactWithGuard>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bShouldGuardNow"), Cond, TEXT("bShouldGuardNow"));
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bIsTargetInFront"), Cond, TEXT("bIsTargetInFront"));
	}

	// 플레이어가 원거리로 멀어지면 바로 다시 고른다 (중거리는 물러난 결과라 대기를 유지)
	LeeAuthoring::AddTierChangeTransition(*EditorData, *Hold, Root, *EvalNode, TEXT("bIsFarTier"));

	// 대기 시간이 지나고 스태미나가 기준값 이상이면 Root. 모자라면 그 자리에서 계속 쉰다 (가드 중에도 스태미나는 회복됨)
	FStateTreeTransition& HoldDone = Hold->AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root);
	HoldDone.bDelayTransition = true;
	HoldDone.DelayDuration = HoldSeconds;
	HoldDone.DelayRandomVariance = HoldVariance;
	TStateTreeEditorNode<FStateTreeCompareFloatCondition>& StaminaOk =
		HoldDone.AddCondition<FStateTreeCompareFloatCondition>(EGenericAICheck::GreaterOrEqual);
	StaminaOk.GetInstanceData().Right = MinStaminaRatio;
	EditorData->AddPropertyBinding(*EvalNode, TEXT("SelfStaminaRatio"), StaminaOk, TEXT("Left"));

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRetreatHold: 컴파일 실패: %s"), *StateTree->GetName());
		return false;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRetreatHold: 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddRetreatHold 완료 (반경 %.0f, 이동 %.1f~%.1f초, 대기 %.1f±%.1f초, 스태미나 기준 %.2f): %s"),
		RetreatRadius, MoveMinSeconds, MoveMaxSeconds, HoldSeconds, HoldVariance, MinStaminaRatio, *Package->GetName());
	return true;
}

// Mid/Far의 Reposition(EQS 이동)이 끝나면 RepositionHold(바라보며 대기, 공격 가능하면 즉시 공격)로 가게 하고 컴파일·저장한다
int32 ULeeStateTreeAuthoringLibrary::AddRepositionHold(UStateTree* StateTree, float HoldSeconds, float HoldVariance)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRepositionHold: StateTree가 비어 있습니다."));
		return -1;
	}

	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRepositionHold: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return -1;
	}

	UStateTreeState& Root = *EditorData->SubTrees[0];
	StateTree->Modify();
	EditorData->Modify();

	int32 PatchedCount = 0;
	for (UStateTreeState* Tier : Root.Children)
	{
		const bool bIsMid = Tier && Tier->Name == TEXT("Mid");
		const bool bIsFar = Tier && Tier->Name == TEXT("Far");
		if (!bIsMid && !bIsFar)
		{
			continue;
		}

		// 같은 구간 안에서 Reposition과 공격 상태들을 찾는다
		UStateTreeState* Reposition = nullptr;
		UStateTreeState* AoeAttack = nullptr;
		UStateTreeState* RangedAttack = nullptr;
		bool bAlreadyPatched = false;
		for (UStateTreeState* Child : Tier->Children)
		{
			if (!Child)
			{
				continue;
			}
			if (Child->Name == TEXT("Reposition"))
			{
				Reposition = Child;
			}
			else if (Child->Name == TEXT("AoeTargetAttack"))
			{
				AoeAttack = Child;
			}
			else if (Child->Name == TEXT("RangedAttack"))
			{
				RangedAttack = Child;
			}
			else if (Child->Name == TEXT("RepositionHold"))
			{
				bAlreadyPatched = true;
			}
		}
		if (!Reposition || bAlreadyPatched)
		{
			continue;
		}

		Tier->Modify();
		Reposition->Modify();

		// --- RepositionHold: 마지막 자식으로 둔다 (진입 조건이 없어도 앞의 Approach가 먼저 선택되므로 전이로만 들어온다) ---
		UStateTreeState& Hold = Tier->AddChildState(TEXT("RepositionHold"));
		TStateTreeEditorNode<FLeeStateTreeTask_FaceTarget>& FaceTask = Hold.AddTask<FLeeStateTreeTask_FaceTarget>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), FaceTask, TEXT("TargetActor"));

		// 공격 가능하면 즉시 공격 — 목적지 상태의 진입 조건이 맞을 때만 전이가 일어나고, 아니면 대기를 계속한다
		for (UStateTreeState* AttackState : { AoeAttack, RangedAttack })
		{
			if (AttackState)
			{
				Hold.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, AttackState);
			}
		}

		// 다른 거리 구간이 되면 다시 고른다
		LeeAuthoring::AddTierChangeTransition(*EditorData, Hold, Root, *EvalNode, TEXT("bIsCloseTier"));
		LeeAuthoring::AddTierChangeTransition(*EditorData, Hold, Root, *EvalNode, bIsMid ? TEXT("bIsFarTier") : TEXT("bIsMidTier"));

		// 대기 시간이 지나면 Root
		FStateTreeTransition& HoldDone = Hold.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root);
		HoldDone.bDelayTransition = true;
		HoldDone.DelayDuration = HoldSeconds;
		HoldDone.DelayRandomVariance = HoldVariance;

		// --- Reposition 완료 → RepositionHold (실패 전이는 그대로) ---
		for (FStateTreeTransition& Transition : Reposition->Transitions)
		{
			if (Transition.Trigger == EStateTreeTransitionTrigger::OnStateCompleted)
			{
				Transition.State = Hold.GetLinkToState();
			}
		}
		++PatchedCount;
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRepositionHold: 컴파일 실패: %s"), *StateTree->GetName());
		return -1;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddRepositionHold: 저장 실패: %s"), *FileName);
		return -1;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddRepositionHold 완료 (구간 %d개, 대기 %.1f±%.1f초): %s"),
		PatchedCount, HoldSeconds, HoldVariance, *Package->GetName());
	return PatchedCount;
}

// 근접 공격이 끝나면 AttackRecover(가드/Idle 랜덤, 짧은 대기)를 거쳐 Root로 가게 하고 컴파일·저장한다
bool ULeeStateTreeAuthoringLibrary::AddAttackRecover(UStateTree* StateTree, float RecoverSeconds, float RecoverVariance)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddAttackRecover: StateTree가 비어 있습니다."));
		return false;
	}

	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddAttackRecover: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	// Root 아래 Close·Reactive Guard, Close 아래 MeleeAttack을 찾는다
	UStateTreeState& Root = *EditorData->SubTrees[0];
	UStateTreeState* CloseState = nullptr;
	UStateTreeState* ReactiveGuardState = nullptr;
	for (UStateTreeState* Child : Root.Children)
	{
		if (Child && Child->Name == TEXT("Close"))
		{
			CloseState = Child;
		}
		else if (Child && Child->Name == TEXT("Reactive Guard"))
		{
			ReactiveGuardState = Child;
		}
	}
	UStateTreeState* MeleeAttack = nullptr;
	if (CloseState)
	{
		for (UStateTreeState* Child : CloseState->Children)
		{
			if (Child && Child->Name == TEXT("MeleeAttack"))
			{
				MeleeAttack = Child;
			}
			else if (Child && Child->Name == TEXT("AttackRecover"))
			{
				UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] AddAttackRecover: 이미 AttackRecover가 있어 건너뜁니다: %s"), *StateTree->GetName());
				return false;
			}
		}
	}
	if (!MeleeAttack || MeleeAttack->Children.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddAttackRecover: Close/MeleeAttack(자식 공격 상태)이 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	StateTree->Modify();
	EditorData->Modify();
	CloseState->Modify();

	// --- AttackRecover: Close의 마지막 자식 (진입 조건이 없어도 앞 상태가 먼저 선택되므로 전이로만 들어온다) ---
	UStateTreeState& Recover = CloseState->AddChildState(TEXT("AttackRecover"));
	Recover.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandom;

	// RecoverGuard: 방패를 든 채 바라본다
	UStateTreeState& RecoverGuard = Recover.AddChildState(TEXT("RecoverGuard"));
	{
		TStateTreeEditorNode<FLeeStateTreeTask_ShieldGuard>& ShieldTask = RecoverGuard.AddTask<FLeeStateTreeTask_ShieldGuard>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), ShieldTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bShouldRefreshPerfect"), ShieldTask, TEXT("bShouldRefreshPerfect"));

		TStateTreeEditorNode<FLeeStateTreeTask_FaceTarget>& FaceTask = RecoverGuard.AddTask<FLeeStateTreeTask_FaceTarget>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), FaceTask, TEXT("TargetActor"));
	}

	// RecoverIdle: 가드를 내리고 바라본다 (공격 직후 빈틈)
	UStateTreeState& RecoverIdle = Recover.AddChildState(TEXT("RecoverIdle"));
	{
		TStateTreeEditorNode<FLeeStateTreeTask_FaceTarget>& FaceTask = RecoverIdle.AddTask<FLeeStateTreeTask_FaceTarget>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), FaceTask, TEXT("TargetActor"));
	}

	// 전이: 공격 감지 → Reactive Guard / 중·원거리 → Root / 대기 끝 → Root
	if (ReactiveGuardState)
	{
		FStateTreeTransition& ToGuard = Recover.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, ReactiveGuardState);
		ToGuard.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithGuard>& Cond = ToGuard.AddCondition<FLeeStateTreeCondition_CanReactWithGuard>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bShouldGuardNow"), Cond, TEXT("bShouldGuardNow"));
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bIsTargetInFront"), Cond, TEXT("bIsTargetInFront"));
	}
	LeeAuthoring::AddTierChangeTransition(*EditorData, Recover, Root, *EvalNode, TEXT("bIsMidTier"));
	LeeAuthoring::AddTierChangeTransition(*EditorData, Recover, Root, *EvalNode, TEXT("bIsFarTier"));

	FStateTreeTransition& RecoverDone = Recover.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Root);
	RecoverDone.bDelayTransition = true;
	RecoverDone.DelayDuration = RecoverSeconds;
	RecoverDone.DelayRandomVariance = RecoverVariance;

	// --- 공격 상태(LightAttack/HeavyAttack) 완료 → AttackRecover (실패 전이는 그대로) ---
	for (UStateTreeState* AttackState : MeleeAttack->Children)
	{
		if (!AttackState)
		{
			continue;
		}
		AttackState->Modify();
		for (FStateTreeTransition& Transition : AttackState->Transitions)
		{
			if (Transition.Trigger == EStateTreeTransitionTrigger::OnStateCompleted)
			{
				Transition.State = Recover.GetLinkToState();
			}
		}
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddAttackRecover: 컴파일 실패: %s"), *StateTree->GetName());
		return false;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddAttackRecover: 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddAttackRecover 완료 (대기 %.2f±%.2f초): %s"), RecoverSeconds, RecoverVariance, *Package->GetName());
	return true;
}
#pragma endregion

#pragma region 26.11.22 추가 - 바짝 붙으면 토큰 우선 예약 후 즉시 공격
namespace LeeAuthoring
{
	/** 이름으로 직계 자식 상태를 찾는다 (없으면 nullptr) */
	inline UStateTreeState* FindChildState(UStateTreeState& Parent, const TCHAR* Name)
	{
		for (UStateTreeState* Child : Parent.Children)
		{
			if (Child && Child->Name == Name)
			{
				return Child;
			}
		}
		return nullptr;
	}

	/** 상태의 Lee Activate Ability Task에 지정된 어빌리티 태그를 읽는다 (없으면 빈 태그) */
	inline FGameplayTag FindActivateAbilityTag(const UStateTreeState& State)
	{
		for (const FStateTreeEditorNode& Task : State.Tasks)
		{
			if (Task.Node.GetScriptStruct() == FLeeStateTreeTask_ActivateAbility::StaticStruct())
			{
				if (const FLeeActivateAbilityInstanceData* Data = Task.Instance.GetPtr<FLeeActivateAbilityInstanceData>())
				{
					return Data->AbilityTag;
				}
			}
		}
		return FGameplayTag();
	}

	/** 진입 조건 / 전이 조건을 같은 코드로 붙이기 위한 오버로드 */
	template<typename T, typename... TArgs>
	TStateTreeEditorNode<T>& AddConditionTo(UStateTreeState& State, TArgs&&... Args)
	{
		return State.AddEnterCondition<T>(Forward<TArgs>(Args)...);
	}

	template<typename T, typename... TArgs>
	TStateTreeEditorNode<T>& AddConditionTo(FStateTreeTransition& Transition, TArgs&&... Args)
	{
		return Transition.AddCondition<T>(Forward<TArgs>(Args)...);
	}

	/**
	 * 우선 공격 조건 묶음: Close 구간(타겟 있음) + 거리 ≤ TriggerDistance + 마지막 우선 공격 후 Interval초 경과
	 * (+ MinStaminaRatio > 0이면 스태미나 비율 ≥ MinStaminaRatio — 후퇴해야 할 때는 공격하지 않게)
	 */
	template<typename TOwner>
	void AddPriorityAttackConditions(UStateTreeEditorData& EditorData, TOwner& Owner, const FStateTreeEditorNode& EvalNode,
	                                 float TriggerDistance, float Interval, float MinStaminaRatio)
	{
		// 타겟이 없으면 DistanceToTarget이 0이 되므로 Close 구간 플래그로 "타겟 있음"을 먼저 보장한다
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& CloseCond = AddConditionTo<FStateTreeCompareBoolCondition>(Owner);
		CloseCond.GetInstanceData().bRight = true;
		EditorData.AddPropertyBinding(EvalNode, TEXT("bIsCloseTier"), CloseCond, TEXT("bLeft"));

		TStateTreeEditorNode<FStateTreeCompareFloatCondition>& DistCond =
			AddConditionTo<FStateTreeCompareFloatCondition>(Owner, EGenericAICheck::LessOrEqual);
		DistCond.GetInstanceData().Right = TriggerDistance;
		EditorData.AddPropertyBinding(EvalNode, TEXT("DistanceToTarget"), DistCond, TEXT("Left"));

		TStateTreeEditorNode<FLeeStateTreeCondition_TimeSinceLastUse>& IntervalCond =
			AddConditionTo<FLeeStateTreeCondition_TimeSinceLastUse>(Owner);
		IntervalCond.GetInstanceData().AttackTag = MyTags::Souls::Attacker_Priority;
		IntervalCond.GetInstanceData().MinSeconds = Interval;
		EditorData.AddPropertyBinding(EvalNode, TEXT("Actor"), IntervalCond, TEXT("RequesterPawn"));

		if (MinStaminaRatio > 0.f)
		{
			TStateTreeEditorNode<FStateTreeCompareFloatCondition>& StaminaCond =
				AddConditionTo<FStateTreeCompareFloatCondition>(Owner, EGenericAICheck::GreaterOrEqual);
			StaminaCond.GetInstanceData().Right = MinStaminaRatio;
			EditorData.AddPropertyBinding(EvalNode, TEXT("SelfStaminaRatio"), StaminaCond, TEXT("Left"));
		}
	}
}

// 바짝 붙은 플레이어에게 토큰을 정원 무시로 예약해 즉시 공격하는 PriorityAttack 상태와 끊기 전이를 붙이고 컴파일·저장한다
bool ULeeStateTreeAuthoringLibrary::AddPriorityCloseAttack(UStateTree* StateTree, float TriggerDistance, float Interval)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddPriorityCloseAttack: StateTree가 비어 있습니다."));
		return false;
	}

	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddPriorityCloseAttack: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	UStateTreeState& Root = *EditorData->SubTrees[0];
	if (LeeAuthoring::FindChildState(Root, TEXT("PriorityAttack")))
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] AddPriorityCloseAttack: 이미 PriorityAttack이 있어 건너뜁니다: %s"), *StateTree->GetName());
		return false;
	}

	UStateTreeState* CloseState = LeeAuthoring::FindChildState(Root, TEXT("Close"));
	UStateTreeState* MeleeAttack = CloseState ? LeeAuthoring::FindChildState(*CloseState, TEXT("MeleeAttack")) : nullptr;
	if (!MeleeAttack || MeleeAttack->Children.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddPriorityCloseAttack: Close/MeleeAttack(자식 공격 상태)이 없습니다: %s"), *StateTree->GetName());
		return false;
	}
	UStateTreeState* AttackRecover = LeeAuthoring::FindChildState(*CloseState, TEXT("AttackRecover"));

	// Retreat(스태미나 부족 후퇴)가 있으면 같은 기준값을 읽어, 후퇴해야 할 스태미나에서는 우선 공격하지 않게 한다
	float MinStaminaRatio = 0.f;
	if (const UStateTreeState* Retreat = LeeAuthoring::FindChildState(*CloseState, TEXT("Retreat")))
	{
		for (const FStateTreeEditorNode& Cond : Retreat->EnterConditions)
		{
			if (Cond.Node.GetScriptStruct() == FStateTreeCompareFloatCondition::StaticStruct())
			{
				if (const FStateTreeCompareFloatConditionInstanceData* Data = Cond.Instance.GetPtr<FStateTreeCompareFloatConditionInstanceData>())
				{
					MinStaminaRatio = static_cast<float>(Data->Right);
				}
			}
		}
	}

	StateTree->Modify();
	EditorData->Modify();
	Root.Modify();
	CloseState->Modify();

	// --- PriorityAttack: Close 바로 앞에 둔다 → Counter·Reactive Guard·Magic Shield가 먼저 검사된다 ---
	UStateTreeState& Priority = Root.AddChildState(TEXT("PriorityAttack"));
	Root.Children.RemoveSingle(&Priority);
	Root.Children.Insert(&Priority, Root.Children.IndexOfByKey(CloseState));
	Priority.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandomWeightedByUtility;
	LeeAuthoring::AddPriorityAttackConditions(*EditorData, Priority, *EvalNode, TriggerDistance, Interval, MinStaminaRatio);

	// 자식: 기존 MeleeAttack의 LightAttack/HeavyAttack과 같은 어빌리티·Consideration, 토큰만 우선 예약
	int32 ChildCount = 0;
	for (const UStateTreeState* Source : MeleeAttack->Children)
	{
		if (!Source)
		{
			continue;
		}
		const FGameplayTag AbilityTag = LeeAuthoring::FindActivateAbilityTag(*Source);
		const bool bIsHeavy = Source->Name == TEXT("HeavyAttack");
		if (!AbilityTag.IsValid() || (!bIsHeavy && Source->Name != TEXT("LightAttack")))
		{
			continue;
		}

		UStateTreeState& AttackState = Priority.AddChildState(*FString::Printf(TEXT("Priority%s"), *Source->Name.ToString()));

		// Consideration은 손으로 튜닝했을 수 있어 값째 복사하고, ID만 새로 발급해 평가기 바인딩을 다시 건다
		for (const FStateTreeEditorNode& SourceConsideration : Source->Considerations)
		{
			FStateTreeEditorNode& Copy = AttackState.Considerations.Add_GetRef(SourceConsideration);
			Copy.ID = FGuid::NewGuid();
			if (Copy.Node.GetScriptStruct() == FLeeConsideration_TimeSinceLastUse::StaticStruct())
			{
				EditorData->AddPropertyBinding(*EvalNode, TEXT("Actor"), Copy, TEXT("RequesterPawn"));
			}
			else if (Copy.Node.GetScriptStruct() == FLeeConsideration_TargetHasTag::StaticStruct())
			{
				EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), Copy, TEXT("TargetActor"));
			}
		}

		const FString ReservationSource = bIsHeavy ? TEXT("AttackerProfileComponent.HeavyAttack") : TEXT("AttackerProfileComponent.LightAttack");
		TStateTreeEditorNode<FLeeStateTreeTask_ClaimAttackToken>& ClaimTask = AttackState.AddTask<FLeeStateTreeTask_ClaimAttackToken>();
		ClaimTask.GetInstanceData().bPriorityClaim = true;
		ClaimTask.GetInstanceData().ExtraRecordTag = MyTags::Souls::Attacker_Priority;
		EditorData->AddPropertyBinding(*EvalNode, TEXT("AttackTokenComponent"), ClaimTask, TEXT("TokenComponent"));
		EditorData->AddPropertyBinding(*EvalNode, ReservationSource, ClaimTask, TEXT("Reservation"));

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& AbilityTask = AttackState.AddTask<FLeeStateTreeTask_ActivateAbility>();
		AbilityTask.GetInstanceData().AbilityTag = AbilityTag;

		// 완료 → 공격 후 숨 고르기(없으면 Root) / 실패 → 짧은 지연 후 Root (일반 근접 공격과 동일)
		AttackState.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState,
			AttackRecover ? AttackRecover : &Root);
		FStateTreeTransition& Failed = AttackState.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		Failed.bDelayTransition = true;
		Failed.DelayDuration = 0.5f;
		Failed.DelayRandomVariance = 0.2f;
		++ChildCount;
	}

	if (ChildCount == 0)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddPriorityCloseAttack: MeleeAttack에서 Light/HeavyAttack 어빌리티 태그를 찾지 못했습니다: %s"), *StateTree->GetName());
		Root.Children.RemoveSingle(&Priority);
		return false;
	}

	// --- 끊기 전이: Close의 대기 상태에만 붙인다 (이미 공격 중이거나 후퇴 중인 상태는 제외) ---
	int32 InterruptCount = 0;
	for (UStateTreeState* Child : CloseState->Children)
	{
		if (!Child || Child->Name == TEXT("MeleeAttack") || Child->Name == TEXT("AoeAttack") || Child->Name == TEXT("Retreat"))
		{
			continue;
		}
		Child->Modify();
		// 배열 끝에 붙여 같은 High 우선순위인 Reactive Guard 전이가 먼저 검사되게 한다
		FStateTreeTransition& ToPriority = Child->AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Priority);
		ToPriority.Priority = EStateTreeTransitionPriority::High;
		LeeAuthoring::AddPriorityAttackConditions(*EditorData, ToPriority, *EvalNode, TriggerDistance, Interval, MinStaminaRatio);
		++InterruptCount;
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddPriorityCloseAttack: 컴파일 실패: %s"), *StateTree->GetName());
		return false;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddPriorityCloseAttack: 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddPriorityCloseAttack 완료 (거리 %.0f, 간격 %.1f초, 스태미나 ≥ %.2f, 공격 %d종, 끊기 전이 %d개): %s"),
		TriggerDistance, Interval, MinStaminaRatio, ChildCount, InterruptCount, *Package->GetName());
	return true;
}
#pragma endregion

#pragma region 26.11.25 추가 - 플레이어 둘레 빈 지점으로 접근
// Mid/Far의 Approach에서 MoveTo(플레이어 직행)를 끄고 빈 지점 접근 Task(EQS 주기 재계산)를 넣은 뒤 컴파일·저장한다
int32 ULeeStateTreeAuthoringLibrary::UseOpenSpotApproach(UStateTree* StateTree, UEnvQuery* ApproachQuery, float RequeryInterval)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0] || !ApproachQuery)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] UseOpenSpotApproach: StateTree 또는 EQS가 비어 있습니다."));
		return -1;
	}

	// 타겟을 내보내는 전투 컨텍스트 Evaluator를 찾는다
	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] UseOpenSpotApproach: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return -1;
	}

	UStateTreeState& Root = *EditorData->SubTrees[0];
	StateTree->Modify();
	EditorData->Modify();

	int32 PatchedCount = 0;
	for (UStateTreeState* Tier : Root.Children)
	{
		if (!Tier || (Tier->Name != TEXT("Mid") && Tier->Name != TEXT("Far")))
		{
			continue;
		}

		for (UStateTreeState* Approach : Tier->Children)
		{
			if (!Approach || Approach->Name != TEXT("Approach"))
			{
				continue;
			}

			// 이미 빈 지점 접근 Task가 있으면 건너뛴다
			const bool bAlreadyPatched = Approach->Tasks.ContainsByPredicate([](const FStateTreeEditorNode& Node)
			{
				return Node.Node.GetScriptStruct() == FLeeStateTreeTask_MoveToEQSLocation::StaticStruct();
			});
			if (bAlreadyPatched)
			{
				continue;
			}

			Approach->Modify();

			// 플레이어 직행 MoveTo는 지우지 않고 끈다 (바인딩을 건드리지 않아 단순하고, 에디터에서 다시 켜면 원래대로 돌아간다)
			for (FStateTreeEditorNode& TaskNode : Approach->Tasks)
			{
				if (TaskNode.Node.GetScriptStruct() == FStateTreeMoveToTask::StaticStruct())
				{
					TaskNode.Node.GetMutable<FStateTreeTaskBase>().bTaskEnabled = false;
				}
			}

			// 플레이어 둘레 빈 지점으로 접근 — 진행 방향을 보고 걷고, 빈 지점이 없으면 플레이어에게 직행한다
			TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& MoveTask = Approach->AddTask<FLeeStateTreeTask_MoveToEQSLocation>();
			FLeeMoveToEQSLocationInstanceData& MoveData = MoveTask.GetInstanceData();
			MoveData.QueryTemplate = ApproachQuery;
			MoveData.RequeryInterval = RequeryInterval;
			MoveData.bFaceTargetWhileMoving = false;
			MoveData.bMoveToTargetOnQueryFail = true;
			// 예전 MoveTo처럼 시간 제한 없이 다가가야 하므로 넉넉히 둔다 (거리 구간이 바뀌면 전이로 먼저 빠져나간다)
			MoveData.MaxMoveDuration = 30.f;
			EditorData->AddPropertyBinding(*EvalNode, TEXT("TargetActor"), MoveTask, TEXT("TargetActor"));

			++PatchedCount;
		}
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] UseOpenSpotApproach: 컴파일 실패: %s"), *StateTree->GetName());
		return -1;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] UseOpenSpotApproach: 저장 실패: %s"), *FileName);
		return -1;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] UseOpenSpotApproach 완료 (Approach %d개, 재계산 %.2f초): %s"), PatchedCount, RequeryInterval, *Package->GetName());
	return PatchedCount;
}
#pragma endregion

#pragma region 26.12.01 추가 - HitReact 상태 (가드·패링 / 회피·퍼펙트 회피)
namespace LeeAuthoring
{
	/** State와 그 아래 모든 자손 State에 Func를 실행한다 */
	void ForEachStateRecursive(UStateTreeState& State, TFunctionRef<void(UStateTreeState&)> Func)
	{
		Func(State);
		for (UStateTreeState* Child : State.Children)
		{
			if (Child)
			{
				ForEachStateRecursive(*Child, Func);
			}
		}
	}

	/** "회피 감지 → Target" OnTick 전이(High)를 State에 추가한다 */
	void AddDodgeTransition(UStateTreeEditorData& EditorData, UStateTreeState& State, UStateTreeState& Target, const FStateTreeEditorNode& EvalNode)
	{
		FStateTreeTransition& ToDodge = State.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Target);
		ToDodge.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithDodge>& Cond = ToDodge.AddCondition<FLeeStateTreeCondition_CanReactWithDodge>();
		EditorData.AddPropertyBinding(EvalNode, TEXT("bShouldDodgeNow"), Cond, TEXT("bShouldDodgeNow"));
	}
}

// 반응 가드 상태를 Root/HitReact 아래로 옮기고 Dodge 형제·전이·Counter를 더한 뒤 컴파일·저장한다
bool ULeeStateTreeAuthoringLibrary::AddHitReactState(UStateTree* StateTree, FName GuardStateName, FName CounterAttackTagName)
{
	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddHitReactState: StateTree가 비어 있습니다."));
		return false;
	}

	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddHitReactState: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	// Root 아래에서 가드 상태·Close·Counter를 찾는다
	UStateTreeState& Root = *EditorData->SubTrees[0];
	UStateTreeState* GuardState = nullptr;
	UStateTreeState* CloseState = nullptr;
	UStateTreeState* CounterState = nullptr;
	int32 GuardIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Root.Children.Num(); ++Index)
	{
		UStateTreeState* Child = Root.Children[Index];
		if (!Child)
		{
			continue;
		}
		if (Child->Name == TEXT("HitReact"))
		{
			UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] AddHitReactState: 이미 HitReact 상태가 있어 건너뜁니다: %s"), *StateTree->GetName());
			return false;
		}
		if (Child->Name == GuardStateName)
		{
			GuardState = Child;
			GuardIndex = Index;
		}
		else if (Child->Name == TEXT("Close"))
		{
			CloseState = Child;
		}
		else if (Child->Name == TEXT("Counter"))
		{
			CounterState = Child;
		}
	}
	if (!GuardState || !CloseState)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddHitReactState: Root 아래에 '%s' 또는 Close 상태가 없습니다: %s"),
			*GuardStateName.ToString(), *StateTree->GetName());
		return false;
	}

	StateTree->Modify();
	EditorData->Modify();
	Root.Modify();
	GuardState->Modify();

	// --- 1) HitReact 부모를 가드 상태가 있던 자리에 끼운다 (근접 거리에서만, 자식을 순서대로 고른다) ---
	UStateTreeState& HitReact = Root.AddChildState(TEXT("HitReact"));
	Root.Children.Remove(&HitReact);
	Root.Children.Insert(&HitReact, GuardIndex);
	HitReact.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	LeeAuthoring::AddBoolTierCondition(*EditorData, HitReact, *EvalNode, TEXT("bIsCloseTier"));

	// --- 2) 가드 상태를 HitReact의 첫 자식으로 옮긴다 (진입 조건·태스크는 그대로) ---
	Root.Children.Remove(GuardState);
	HitReact.Children.Add(GuardState);
	GuardState->Parent = &HitReact;

	// --- 3) Dodge 자식: 회피 감지 시 회피 어빌리티(Ability_Dodge) 실행 ---
	UStateTreeState& Dodge = HitReact.AddChildState(TEXT("Dodge"));
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithDodge>& DodgeCond =
			Dodge.AddEnterCondition<FLeeStateTreeCondition_CanReactWithDodge>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bShouldDodgeNow"), DodgeCond, TEXT("bShouldDodgeNow"));

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& DodgeTask = Dodge.AddTask<FLeeStateTreeTask_ActivateAbility>();
		DodgeTask.GetInstanceData().AbilityTag = MyTags::Souls::Ability_Dodge;
		DodgeTask.GetInstanceData().TimeoutSeconds = 3.f;
		// 회피는 공격 태그(Status_Attack_Attacking)가 없으므로 태그 폴링으로 끝내면 안 된다
		DodgeTask.GetInstanceData().bUseTagPollingFallback = false;

		Dodge.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		Dodge.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
	}

	// 가드 중 다음 타격에 회피가 뽑히면 회피로 바꾼다 (회피 어빌리티가 가드를 취소한다)
	LeeAuthoring::AddDodgeTransition(*EditorData, *GuardState, Dodge, *EvalNode);

	// --- 4) 퍼펙트 회피 반격용 Counter (없으면 만든다 — 퍼펙트 가드 반격과 같은 CounterWindow 태그 사용) ---
	if (!CounterState)
	{
		const FGameplayTag CounterTag = FGameplayTag::RequestGameplayTag(CounterAttackTagName, /*ErrorIfNotFound*/false);
		if (CounterTag.IsValid())
		{
			UStateTreeState& Counter = Root.AddChildState(TEXT("Counter"));
			Root.Children.Remove(&Counter);
			Root.Children.Insert(&Counter, 0);

			TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& WindowCond =
				Counter.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
			WindowCond.GetInstanceData().Tag = MyTags::Souls::Status_CounterWindow;

			TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& CounterTask = Counter.AddTask<FLeeStateTreeTask_ActivateAbility>();
			CounterTask.GetInstanceData().AbilityTag = CounterTag;

			Counter.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
			Counter.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
			CounterState = &Counter;
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] AddHitReactState: 반격 태그 '%s'가 없어 Counter를 만들지 않았습니다 (퍼펙트 회피 후 반격 없음)."),
				*CounterAttackTagName.ToString());
		}
	}

	// 퍼펙트 회피에 성공하면(CounterWindow) 회피 몽타주가 끝나길 기다리지 않고 바로 반격으로 넘어간다
	{
		FStateTreeTransition& ToCounter = Dodge.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState,
			CounterState ? CounterState : &Root);
		ToCounter.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& WindowCond = ToCounter.AddCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
		WindowCond.GetInstanceData().Tag = MyTags::Souls::Status_CounterWindow;
	}

	// --- 5) 다른 상태에서 가드 상태로 가던 전이 → HitReact (HitReact 안의 전이는 제외) ---
	int32 RetargetedCount = 0;
	const FGuid GuardID = GuardState->ID;
	LeeAuthoring::ForEachStateRecursive(Root, [&](UStateTreeState& State)
	{
		if (State.Parent == &HitReact || &State == &HitReact)
		{
			return;
		}
		for (FStateTreeTransition& Transition : State.Transitions)
		{
			if (Transition.State.ID == GuardID)
			{
				State.Modify();
				Transition.State = HitReact.GetLinkToState();
				++RetargetedCount;
			}
		}
	});

	// --- 6) Close 아래 행동 상태마다 "회피 감지 → HitReact" 전이 (부모에 두면 손자 상태에도 적용된다) ---
	int32 DodgeTransitionCount = 0;
	for (UStateTreeState* Child : CloseState->Children)
	{
		if (Child)
		{
			Child->Modify();
			LeeAuthoring::AddDodgeTransition(*EditorData, *Child, HitReact, *EvalNode);
			++DodgeTransitionCount;
		}
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddHitReactState: 컴파일 실패: %s"), *StateTree->GetName());
		return false;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddHitReactState: 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddHitReactState 완료 (가드 '%s', 전이 변경 %d개, 회피 전이 %d개, Counter %s): %s"),
		*GuardStateName.ToString(), RetargetedCount, DodgeTransitionCount, CounterState ? TEXT("있음") : TEXT("없음"), *Package->GetName());
	return true;
}

// 26.12.02 추가 - 보스 트리의 가드 상태 뒤에 Reactive Dodge 상태를 넣고, 가드로 가던 상태들에 회피 전이를 더한 뒤 컴파일·저장한다
bool ULeeStateTreeAuthoringLibrary::AddBossDodgeState(UStateTree* StateTree, FName GuardStateName)
{
	static const FName DodgeStateName(TEXT("Reactive Dodge"));

	UStateTreeEditorData* EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->SubTrees.IsEmpty() || !EditorData->SubTrees[0])
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddBossDodgeState: StateTree가 비어 있습니다."));
		return false;
	}

	const FStateTreeEditorNode* EvalNode = EditorData->Evaluators.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FLeeStateTreeEvaluator_CombatContext::StaticStruct();
	});
	if (!EvalNode)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddBossDodgeState: Lee Combat Context 평가기가 없습니다: %s"), *StateTree->GetName());
		return false;
	}

	// Root 아래에서 가드·Counter 상태를 찾는다
	UStateTreeState& Root = *EditorData->SubTrees[0];
	UStateTreeState* GuardState = nullptr;
	UStateTreeState* CounterState = nullptr;
	int32 GuardIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Root.Children.Num(); ++Index)
	{
		UStateTreeState* Child = Root.Children[Index];
		if (!Child)
		{
			continue;
		}
		if (Child->Name == DodgeStateName)
		{
			UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] AddBossDodgeState: 이미 Reactive Dodge가 있어 건너뜁니다: %s"), *StateTree->GetName());
			return false;
		}
		if (Child->Name == GuardStateName)
		{
			GuardState = Child;
			GuardIndex = Index;
		}
		else if (Child->Name == TEXT("Counter"))
		{
			CounterState = Child;
		}
	}
	if (!GuardState)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddBossDodgeState: Root 아래에 '%s' 상태가 없습니다: %s"),
			*GuardStateName.ToString(), *StateTree->GetName());
		return false;
	}

	StateTree->Modify();
	EditorData->Modify();
	Root.Modify();

	// --- 1) 가드 상태 바로 뒤에 Reactive Dodge (근접 거리 + 회피 감지 → 회피 어빌리티) ---
	UStateTreeState& Dodge = Root.AddChildState(DodgeStateName);
	Root.Children.Remove(&Dodge);
	Root.Children.Insert(&Dodge, GuardIndex + 1);
	LeeAuthoring::AddBoolTierCondition(*EditorData, Dodge, *EvalNode, TEXT("bIsCloseTier"));
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithDodge>& DodgeCond = Dodge.AddEnterCondition<FLeeStateTreeCondition_CanReactWithDodge>();
		EditorData->AddPropertyBinding(*EvalNode, TEXT("bShouldDodgeNow"), DodgeCond, TEXT("bShouldDodgeNow"));

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& DodgeTask = Dodge.AddTask<FLeeStateTreeTask_ActivateAbility>();
		DodgeTask.GetInstanceData().AbilityTag = MyTags::Souls::Ability_Dodge;
		DodgeTask.GetInstanceData().TimeoutSeconds = 3.f;
		// 회피는 공격 태그가 없으므로 태그 폴링으로 끝내면 안 된다
		DodgeTask.GetInstanceData().bUseTagPollingFallback = false;

		Dodge.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		Dodge.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
	}

	// --- 2) 퍼펙트 회피(CounterWindow)면 회피 몽타주가 끝나길 기다리지 않고 바로 반격 ---
	if (CounterState)
	{
		FStateTreeTransition& ToCounter = Dodge.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, CounterState);
		ToCounter.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& WindowCond = ToCounter.AddCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
		WindowCond.GetInstanceData().Tag = MyTags::Souls::Status_CounterWindow;
	}

	// --- 3) 가드 상태로 가는 전이가 있는 상태(추격·스트레이프 등)와 가드 상태 자신에 "회피 감지 → Reactive Dodge" 전이 ---
	int32 DodgeTransitionCount = 0;
	const FGuid GuardID = GuardState->ID;
	for (UStateTreeState* Child : Root.Children)
	{
		if (!Child || Child == &Dodge)
		{
			continue;
		}
		const bool bGoesToGuard = Child == GuardState || Child->Transitions.ContainsByPredicate([&GuardID](const FStateTreeTransition& Transition)
		{
			return Transition.State.ID == GuardID;
		});
		if (bGoesToGuard)
		{
			Child->Modify();
			LeeAuthoring::AddDodgeTransition(*EditorData, *Child, Dodge, *EvalNode);
			++DodgeTransitionCount;
		}
	}

	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddBossDodgeState: 컴파일 실패: %s"), *StateTree->GetName());
		return false;
	}

	UPackage* Package = StateTree->GetOutermost();
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] AddBossDodgeState: 저장 실패: %s"), *FileName);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] AddBossDodgeState 완료 (가드 '%s', 회피 전이 %d개, Counter %s): %s"),
		*GuardStateName.ToString(), DodgeTransitionCount, CounterState ? TEXT("있음") : TEXT("없음"), *Package->GetName());
	return true;
}
#pragma endregion

#pragma region 26.12.03 추가 - 원거리 AI 위치 EQS
// 원거리 AI 위치 EQS(엄폐 / 엿보기 / 가까운 재배치)를 만들어 저장한다. 같은 이름이 있으면 그 에셋을 돌려준다
UEnvQuery* ULeeStateTreeAuthoringLibrary::BuildRangedPositionQuery(const FString& PackagePath, const FString& AssetName, ELeeRangedQueryKind Kind,
	TSubclassOf<UEnvQueryContext> TargetContext, float InnerRadius, float OuterRadius, float MinTargetDistance)
{
	if (!TargetContext)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] BuildRangedPositionQuery: TargetContext가 비어 있습니다."));
		return nullptr;
	}

	const FString PackageName = PackagePath / AssetName;
	if (UEnvQuery* Existing = LoadObject<UEnvQuery>(nullptr, *(PackageName + TEXT(".") + AssetName), nullptr, LOAD_NoWarn))
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeAuthoring] BuildRangedPositionQuery: 이미 있어 그대로 씁니다: %s"), *PackageName);
		return Existing;
	}

	UPackage* Package = CreatePackage(*PackageName);
	UEnvQuery* Query = NewObject<UEnvQuery>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	UEnvQueryOption* Option = NewObject<UEnvQueryOption>(Query, NAME_None, RF_Transactional);
	Query->GetOptionsMutable().Add(Option);

	// 생성기: 내(Querier) 주변 도넛 — 링 4개 × 링당 16점
	UEnvQueryGenerator_Donut* Donut = NewObject<UEnvQueryGenerator_Donut>(Option, NAME_None, RF_Transactional);
	Donut->InnerRadius.DefaultValue = InnerRadius;
	Donut->OuterRadius.DefaultValue = FMath::Max(OuterRadius, InnerRadius + 50.0f);
	Donut->NumberOfRings.DefaultValue = 4;
	Donut->PointsPerRing.DefaultValue = 16;
	Donut->Center = UEnvQueryContext_Querier::StaticClass();
	Option->Generator = Donut;

	// 1) 지금 위치에서 걸어갈 수 있는 지점만
	UEnvQueryTest_Pathfinding* PathTest = NewObject<UEnvQueryTest_Pathfinding>(Option, NAME_None, RF_Transactional);
	PathTest->TestMode = EEnvTestPathfinding::PathExist;
	PathTest->Context = UEnvQueryContext_Querier::StaticClass();
	PathTest->TestPurpose = EEnvTestPurpose::Filter;
	PathTest->BoolValue.DefaultValue = true;
	PathTest->TestComment = TEXT("걸어갈 수 있는 지점만");
	Option->Tests.Add(PathTest);

	// 2) 타깃과 너무 가까운 지점 제외
	UEnvQueryTest_Distance* TargetDistance = NewObject<UEnvQueryTest_Distance>(Option, NAME_None, RF_Transactional);
	TargetDistance->TestMode = EEnvTestDistance::Distance2D;
	TargetDistance->DistanceTo = TargetContext;
	TargetDistance->TestPurpose = EEnvTestPurpose::Filter;
	TargetDistance->FilterType = EEnvTestFilterType::Minimum;
	TargetDistance->FloatValueMin.DefaultValue = MinTargetDistance;
	TargetDistance->TestComment = TEXT("타깃과 최소 거리");
	Option->Tests.Add(TargetDistance);

	// 3) 다른 적이 서 있거나 가는 자리와 겹치지 않게
	UEnvQueryTest_Distance* OtherEnemies = NewObject<UEnvQueryTest_Distance>(Option, NAME_None, RF_Transactional);
	OtherEnemies->TestMode = EEnvTestDistance::Distance2D;
	OtherEnemies->DistanceTo = ULeeEnvQueryContext_OtherEnemies::StaticClass();
	OtherEnemies->TestPurpose = EEnvTestPurpose::Filter;
	OtherEnemies->FilterType = EEnvTestFilterType::Minimum;
	OtherEnemies->FloatValueMin.DefaultValue = 150.0f;
	OtherEnemies->TestComment = TEXT("다른 적과 150cm 이상");
	Option->Tests.Add(OtherEnemies);

	// 4) 타깃 시야 — 엄폐는 "막힌" 지점(BoolValue=true: 트레이스가 맞아야 통과), 나머지는 "트인" 지점.
	//    지점은 바닥 높이라 몸통 높이(100)로, 타깃은 눈 높이(60)로 올려 검사한다
	UEnvQueryTest_Trace* SightTest = NewObject<UEnvQueryTest_Trace>(Option, NAME_None, RF_Transactional);
	SightTest->Context = TargetContext;
	SightTest->TestPurpose = EEnvTestPurpose::Filter;
	SightTest->BoolValue.DefaultValue = (Kind == ELeeRangedQueryKind::Cover);
	SightTest->ItemHeightOffset.DefaultValue = 100.0f;
	SightTest->ContextHeightOffset.DefaultValue = 60.0f;
	SightTest->TestComment = Kind == ELeeRangedQueryKind::Cover ? TEXT("타깃 눈에 안 보이는 지점만 (숨는 곳)") : TEXT("타깃이 보이는 지점만 (쏠 수 있는 곳)");
	Option->Tests.Add(SightTest);

	// 5) 점수: 나에게서 가까울수록 높음 (짧게 움직이기)
	UEnvQueryTest_Distance* NearSelf = NewObject<UEnvQueryTest_Distance>(Option, NAME_None, RF_Transactional);
	NearSelf->TestMode = EEnvTestDistance::Distance2D;
	NearSelf->DistanceTo = UEnvQueryContext_Querier::StaticClass();
	NearSelf->TestPurpose = EEnvTestPurpose::Score;
	NearSelf->ScoringEquation = EEnvTestScoreEquation::InverseLinear;
	NearSelf->TestComment = TEXT("가까운 지점일수록 높은 점수");
	Option->Tests.Add(NearSelf);

	for (int32 Index = 0; Index < Option->Tests.Num(); ++Index)
	{
		Option->Tests[Index]->TestOrder = Index;
	}

	FAssetRegistryModule::AssetCreated(Query);
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, Query, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] BuildRangedPositionQuery: 저장 실패: %s"), *FileName);
		return nullptr;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] 원거리 위치 EQS 생성 (%s, 반경 %.0f~%.0f, 타깃 최소 %.0f): %s"),
		Kind == ELeeRangedQueryKind::Cover ? TEXT("엄폐") : Kind == ELeeRangedQueryKind::Peek ? TEXT("엿보기") : TEXT("가까운 재배치"),
		InnerRadius, OuterRadius, MinTargetDistance, *PackageName);
	return Query;
}
#pragma endregion

#pragma region 26.12.02 추가 - 일반 적 공용 전투 트리
namespace LeeAuthoring
{
	/** 진입 조건: 평가기 bool 출력 == bExpected */
	void AddBoolCondition(UStateTreeEditorData& EditorData, UStateTreeState& State, const FStateTreeEditorNode& EvalNode,
	                      const TCHAR* Property, bool bExpected)
	{
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Cond = State.AddEnterCondition<FStateTreeCompareBoolCondition>();
		Cond.GetInstanceData().bRight = bExpected;
		EditorData.AddPropertyBinding(EvalNode, Property, Cond, TEXT("bLeft"));
	}

	/** OnTick 전이: 평가기 bool 출력 == bExpected 이면 Target으로 */
	void AddBoolTransition(UStateTreeEditorData& EditorData, UStateTreeState& State, UStateTreeState& Target, const FStateTreeEditorNode& EvalNode,
	                       const TCHAR* Property, bool bExpected, EStateTreeTransitionPriority Priority = EStateTreeTransitionPriority::Normal)
	{
		FStateTreeTransition& Transition = State.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Target);
		Transition.Priority = Priority;
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Cond = Transition.AddCondition<FStateTreeCompareBoolCondition>();
		Cond.GetInstanceData().bRight = bExpected;
		EditorData.AddPropertyBinding(EvalNode, Property, Cond, TEXT("bLeft"));
	}

	/** 걷기/달리기 태스크 — 속도는 평가기 출력(데이터 에셋 값)에 바인딩 */
	void AddGait(UStateTreeEditorData& EditorData, UStateTreeState& State, const FStateTreeEditorNode& EvalNode, ELeeMovementGait Gait)
	{
		TStateTreeEditorNode<FLeeStateTreeTask_SetMovementGait>& Task = State.AddTask<FLeeStateTreeTask_SetMovementGait>();
		Task.GetInstanceData().Gait = Gait;
		EditorData.AddPropertyBinding(EvalNode, TEXT("WalkSpeed"), Task, TEXT("WalkSpeed"));
		EditorData.AddPropertyBinding(EvalNode, TEXT("RunSpeed"), Task, TEXT("RunSpeed"));
	}

	/** 확률로 가드를 드는 방패 가드 태스크 — ChanceProperty는 평가기 출력 이름 (가드가 없는 적은 데이터에서 0) */
	void AddShieldGuard(UStateTreeEditorData& EditorData, UStateTreeState& State, const FStateTreeEditorNode& EvalNode, const TCHAR* ChanceProperty)
	{
		TStateTreeEditorNode<FLeeStateTreeTask_ShieldGuard>& Task = State.AddTask<FLeeStateTreeTask_ShieldGuard>();
		EditorData.AddPropertyBinding(EvalNode, TEXT("TargetActor"), Task, TEXT("TargetActor"));
		EditorData.AddPropertyBinding(EvalNode, TEXT("bShouldRefreshPerfect"), Task, TEXT("bShouldRefreshPerfect"));
		EditorData.AddPropertyBinding(EvalNode, ChanceProperty, Task, TEXT("KeepChance"));
	}

	/** 타깃 둘레 돌기 태스크 — 반경·시간·방향 전환 주기를 평가기 출력에 바인딩 */
	TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& AddStrafe(UStateTreeEditorData& EditorData, UStateTreeState& State,
	                                                                       const FStateTreeEditorNode& EvalNode, const TCHAR* RadiusProperty)
	{
		TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& Task = State.AddTask<FLeeStateTreeTask_StrafeAroundTarget>();
		EditorData.AddPropertyBinding(EvalNode, TEXT("TargetActor"), Task, TEXT("TargetActor"));
		EditorData.AddPropertyBinding(EvalNode, RadiusProperty, Task, TEXT("StrafeRadius"));
		EditorData.AddPropertyBinding(EvalNode, TEXT("StrafeMinSeconds"), Task, TEXT("MinDuration"));
		EditorData.AddPropertyBinding(EvalNode, TEXT("StrafeMaxSeconds"), Task, TEXT("MaxDuration"));
		EditorData.AddPropertyBinding(EvalNode, TEXT("StrafeDirectionChangeInterval"), Task, TEXT("DirectionChangeInterval"));
		return Task;
	}

	/** EQS 지점 이동 태스크 — 쿼리는 평가기 출력(데이터 에셋의 EQS)에 바인딩 */
	TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& AddEqsMove(UStateTreeEditorData& EditorData, UStateTreeState& State,
	                                                                      const FStateTreeEditorNode& EvalNode, const TCHAR* QueryProperty)
	{
		TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& Task = State.AddTask<FLeeStateTreeTask_MoveToEQSLocation>();
		EditorData.AddPropertyBinding(EvalNode, TEXT("TargetActor"), Task, TEXT("TargetActor"));
		EditorData.AddPropertyBinding(EvalNode, QueryProperty, Task, TEXT("QueryTemplate"));
		return Task;
	}

	/** 공격 가능 조건 노드에 타깃·토큰 바인딩 */
	template<typename TNode>
	void BindAttackInputs(UStateTreeEditorData& EditorData, const FStateTreeEditorNode& EvalNode, TNode& Node)
	{
		EditorData.AddPropertyBinding(EvalNode, TEXT("TargetActor"), Node, TEXT("TargetActor"));
		EditorData.AddPropertyBinding(EvalNode, TEXT("AttackTokenComponent"), Node, TEXT("TokenComponent"));
	}

	/**
	 * 대기·이동·후딜 중 끊고 들어가는 전이 3개 (High).
	 * 가드 감지 → React, 회피 감지 → React, 끼어드는 공격(반격·근접 우선) 가능 → InterruptAttack
	 * 26.12.02 수정 - bIncludeAttack=false면 반응 전이 2개만 둔다 (공격 후딜은 끼어드는 공격으로 끊지 않음 —
	 *                 근접 우선이 후딜을 끊어 2.5초 박자로 반복되던 문제)
	 */
	void AddInterruptTransitions(UStateTreeEditorData& EditorData, UStateTreeState& State, UStateTreeState& React, UStateTreeState& InterruptAttack,
	                             const FStateTreeEditorNode& EvalNode, bool bIncludeAttack = true)
	{
		FStateTreeTransition& ToGuard = State.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &React);
		ToGuard.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithGuard>& GuardCond = ToGuard.AddCondition<FLeeStateTreeCondition_CanReactWithGuard>();
		EditorData.AddPropertyBinding(EvalNode, TEXT("bShouldGuardNow"), GuardCond, TEXT("bShouldGuardNow"));
		EditorData.AddPropertyBinding(EvalNode, TEXT("bIsTargetInFront"), GuardCond, TEXT("bIsTargetInFront"));

		AddDodgeTransition(EditorData, State, React, EvalNode);

		if (!bIncludeAttack)
		{
			return;
		}

		FStateTreeTransition& ToAttack = State.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &InterruptAttack);
		ToAttack.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_CanSelectAttack>& AttackCond = ToAttack.AddCondition<FLeeStateTreeCondition_CanSelectAttack>();
		AttackCond.GetInstanceData().bInterruptOnly = true;
		BindAttackInputs(EditorData, EvalNode, AttackCond);
	}

	/** 실패 시 Root로 가되 같은 틱에 다시 실패하는 반복을 늦추는 지연 전이 */
	void AddDelayedFailToRoot(UStateTreeState& State, UStateTreeState& Root)
	{
		FStateTreeTransition& Failed = State.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		Failed.bDelayTransition = true;
		Failed.DelayDuration = 0.5f;
		Failed.DelayRandomVariance = 0.2f;
	}
}

// 일반 적 공용 전투 트리를 새 버전으로 생성·컴파일·저장한다 (숫자는 모두 평가기 출력 = 데이터 에셋 값에 바인딩)
UStateTree* ULeeStateTreeAuthoringLibrary::BuildSharedEnemyCombatTree(const FString& PackagePath, const FString& BaseAssetName,
	TSubclassOf<UStateTreeTaskBlueprintBase> PatrolTaskClass)
{
	using namespace LeeAuthoring;

	const FString AssetName = MakeVersionedAssetName(PackagePath, BaseAssetName);
	if (AssetName.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] BuildSharedEnemyCombatTree: 사용 가능한 버전 이름이 없습니다: %s"), *BaseAssetName);
		return nullptr;
	}

	const FString PackageName = PackagePath / AssetName;
	UPackage* Package = CreatePackage(*PackageName);
	UStateTree* StateTree = NewObject<UStateTree>(Package, UStateTree::StaticClass(), *AssetName, RF_Public | RF_Standalone | RF_Transactional);

	// EditorData + AI 스키마 (BuildEnemyCombatStateTree와 같은 절차)
	const TNonNullSubclassOf<UStateTreeEditorData> EditorDataClass =
		FStateTreeEditorModule::GetModule().GetEditorDataClass(UStateTreeAIComponentSchema::StaticClass());
	UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(StateTree, EditorDataClass, NAME_None, RF_Transactional);
	EditorData->Schema = NewObject<UStateTreeSchema>(EditorData, UStateTreeAIComponentSchema::StaticClass());
	StateTree->EditorData = EditorData;

	// 26.12.02 추가 - 순찰 BP 태스크의 AIController 변수가 BP 컨트롤러 타입이면, 스키마의 컨트롤러 클래스도 같게 맞춘다.
	// 다르면 그 Context 변수가 자동 연결되지 않아 컴파일이 실패한다 (기존 트리는 에디터에서 손으로 맞춰 둔 값)
	if (PatrolTaskClass)
	{
		const FObjectProperty* ControllerProperty = FindFProperty<FObjectProperty>(PatrolTaskClass.Get(), TEXT("AIController"));
		FClassProperty* SchemaClassProperty = FindFProperty<FClassProperty>(UStateTreeAIComponentSchema::StaticClass(), TEXT("AIControllerClass"));
		if (ControllerProperty && SchemaClassProperty && ControllerProperty->PropertyClass->IsChildOf(AAIController::StaticClass()))
		{
			SchemaClassProperty->SetObjectPropertyValue_InContainer(EditorData->Schema, ControllerProperty->PropertyClass);

			// 값만 바꾸면 스키마의 Context 정보(ContextDataDescs)가 갱신되지 않는다.
			// 에디터에서 편집할 때처럼 변경 알림을 보내야 스키마가 컨트롤러 Context 타입을 새 클래스로 바꾼다 (26.12.02 v02 생성 실패 원인)
			FEditPropertyChain PropertyChain;
			PropertyChain.AddHead(SchemaClassProperty);
			PropertyChain.SetActivePropertyNode(SchemaClassProperty);
			FPropertyChangedEvent ChangeEvent(SchemaClassProperty, EPropertyChangeType::ValueSet);
			FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangeEvent);
			EditorData->Schema->PostEditChangeChainProperty(ChainEvent);
		}
	}

	TStateTreeEditorNode<FLeeStateTreeEvaluator_CombatContext>& Eval = EditorData->AddEvaluator<FLeeStateTreeEvaluator_CombatContext>();

	UStateTreeState& Root = EditorData->AddRootState();
	Root.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;

	// =====================================================================
	// Combat — 타깃이 있는 동안. 자식: React → Attack → Maneuver → Recover(전이로만 들어감)
	// =====================================================================
	UStateTreeState& Combat = Root.AddChildState(TEXT("Combat"));
	Combat.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	AddBoolCondition(*EditorData, Combat, Eval, TEXT("bHasTarget"), true);
	// 타깃을 잃으면 무엇을 하든 다시 고른다 (→ Idle)
	AddBoolTransition(*EditorData, Combat, Root, Eval, TEXT("bHasTarget"), false);

	UStateTreeState& React = Combat.AddChildState(TEXT("React"));
	// 26.12.03 추가 - 원거리 몹 엄폐 (조준당하면 숨었다가 엿보고 쏜다). 데이터 bUseCover인 몹만 진입
	UStateTreeState& Cover = Combat.AddChildState(TEXT("Cover"));
	UStateTreeState& Attack = Combat.AddChildState(TEXT("Attack"));
	UStateTreeState& Maneuver = Combat.AddChildState(TEXT("Maneuver"));
	UStateTreeState& Recover = Combat.AddChildState(TEXT("Recover"));
	// 26.12.02 추가 - 끼어드는 공격(반격·근접 우선)만 고르는 공격 상태. 대기·후딜을 끊는 전이로만 들어온다
	// (일반 Attack으로 들어가면 일반 공격이 뽑혀 근접 우선 간격이 기록되지 않고, 후딜이 매번 끊긴다)
	UStateTreeState& InterruptAttack = Combat.AddChildState(TEXT("InterruptAttack"));
	// 26.12.03 추가 - 공격 뒤 지금 거리 그대로 옆으로 잠깐 이동 (데이터 SidestepChance 확률, 공격 완료 전이로만 들어온다)
	UStateTreeState& Sidestep = Combat.AddChildState(TEXT("Sidestep"));

	// 26.12.03 추가 - 대기·이동 중 "엄폐해야 함"이면 바로 Cover로 (공격 중에는 끊지 않는다 — 쏘던 화살은 쏜다)
	auto AddCoverTransition = [&](UStateTreeState& State)
	{
		AddBoolTransition(*EditorData, State, Cover, Eval, TEXT("bShouldTakeCover"), true, EStateTreeTransitionPriority::High);
	};

	// --- React: 플레이어 공격 감지 시 가드 / 마법 쉴드 / 회피 (근접 거리, 반격 기회가 아닐 때) ---
	React.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	AddBoolCondition(*EditorData, React, Eval, TEXT("bIsCloseTier"), true);
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& NotCounter = React.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
		NotCounter.GetInstanceData().Tag = MyTags::Souls::Status_CounterWindow;
		NotCounter.GetInstanceData().bInvert = true;
	}

	UStateTreeState& Guard = React.AddChildState(TEXT("Guard"));
	UStateTreeState& Shield = React.AddChildState(TEXT("Shield"));
	UStateTreeState& Dodge = React.AddChildState(TEXT("Dodge"));

	// Guard: 가드 어빌리티가 있는 적 (방패)
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasAbility>& HasGuard = Guard.AddEnterCondition<FLeeStateTreeCondition_SelfHasAbility>();
		HasGuard.GetInstanceData().AbilityTag = MyTags::Souls::Ability_Guard;
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithGuard>& GuardCond = Guard.AddEnterCondition<FLeeStateTreeCondition_CanReactWithGuard>();
		EditorData->AddPropertyBinding(Eval, TEXT("bShouldGuardNow"), GuardCond, TEXT("bShouldGuardNow"));
		EditorData->AddPropertyBinding(Eval, TEXT("bIsTargetInFront"), GuardCond, TEXT("bIsTargetInFront"));

		TStateTreeEditorNode<FLeeStateTreeTask_ReactiveGuard>& GuardTask = Guard.AddTask<FLeeStateTreeTask_ReactiveGuard>();
		GuardTask.GetInstanceData().MinDuration = 10.f; // 위협이 끝나면 끝나므로 시간으로는 끝나지 않게
		GuardTask.GetInstanceData().MaxDuration = 10.f;
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), GuardTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(Eval, TEXT("bGuardThreatActive"), GuardTask, TEXT("bGuardThreatActive"));

		Guard.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		Guard.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		AddDodgeTransition(*EditorData, Guard, Dodge, Eval); // 가드 중 다음 타격에 회피가 뽑히면 회피로
	}

	// Shield: 마법 쉴드 어빌리티가 있는 적 — 쉴드를 켜고 크게 돌며 거리를 벌린다
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasAbility>& HasShield = Shield.AddEnterCondition<FLeeStateTreeCondition_SelfHasAbility>();
		HasShield.GetInstanceData().AbilityTag = MyTags::Souls::Ability_MagicShield;
		AddBoolCondition(*EditorData, Shield, Eval, TEXT("bShouldGuardNow"), true);
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& NotCooldown = Shield.AddEnterCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
		NotCooldown.GetInstanceData().Tag = MyTags::Souls::Cooldown_MagicShield;
		NotCooldown.GetInstanceData().bInvert = true;

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& ShieldTask = Shield.AddTask<FLeeStateTreeTask_ActivateAbility>();
		ShieldTask.GetInstanceData().AbilityTag = MyTags::Souls::Ability_MagicShield;
		ShieldTask.GetInstanceData().bUseTagPollingFallback = false; // 쉴드는 공격 태그가 없다

		AddGait(*EditorData, Shield, Eval, ELeeMovementGait::Walk);
		TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& ShieldStrafe = AddStrafe(*EditorData, Shield, Eval, TEXT("ShieldStrafeRadius"));
		ShieldStrafe.GetNode().bConsideredForCompletion = false; // 상태 종료는 쉴드 어빌리티 종료로만
		ShieldStrafe.GetInstanceData().RadiusRecoverySpeed = 450.f;

		Shield.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		AddDelayedFailToRoot(Shield, Root);
		AddDodgeTransition(*EditorData, Shield, Dodge, Eval);
	}

	// Dodge: 회피·퍼펙트 회피 → 퍼펙트면 바로 반격(Attack이 반격 공격을 먼저 고른다)
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_CanReactWithDodge>& DodgeCond = Dodge.AddEnterCondition<FLeeStateTreeCondition_CanReactWithDodge>();
		EditorData->AddPropertyBinding(Eval, TEXT("bShouldDodgeNow"), DodgeCond, TEXT("bShouldDodgeNow"));

		TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& DodgeTask = Dodge.AddTask<FLeeStateTreeTask_ActivateAbility>();
		DodgeTask.GetInstanceData().AbilityTag = MyTags::Souls::Ability_Dodge;
		DodgeTask.GetInstanceData().TimeoutSeconds = 3.f;
		DodgeTask.GetInstanceData().bUseTagPollingFallback = false;

		Dodge.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		Dodge.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);

		FStateTreeTransition& ToCounter = Dodge.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Attack);
		ToCounter.Priority = EStateTreeTransitionPriority::High;
		TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasGameplayTag>& WindowCond = ToCounter.AddCondition<FLeeStateTreeCondition_SelfHasGameplayTag>();
		WindowCond.GetInstanceData().Tag = MyTags::Souls::Status_CounterWindow;
	}

	// --- 26.12.03 추가 - Cover: 조준당하면 숨는다 → 숨어서 기다린다 → 가까운 사격 지점으로 엿보러 나간다 (→ Root에서 Attack) ---
	// 숨을 곳이 없으면 NoCover: 회피 또는 가드 자세 (가진 어빌리티 중 무작위)
	{
		Cover.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
		AddBoolCondition(*EditorData, Cover, Eval, TEXT("bShouldTakeCover"), true);

		// 엄폐 행동 동안 Status.AI.InCover — 평가기가 이 태그로 엄폐 쿨다운을 잰다
		TStateTreeEditorNode<FLeeStateTreeTask_AddLooseTagWhileActive>& TagTask = Cover.AddTask<FLeeStateTreeTask_AddLooseTagWhileActive>();
		TagTask.GetInstanceData().Tag = MyTags::Souls::Status_AI_InCover;
		TagTask.GetNode().bConsideredForCompletion = false;

		// 숨는 중에도 근접 공격에는 가드·회피로 반응한다
		AddInterruptTransitions(*EditorData, Cover, React, InterruptAttack, Eval, /*bIncludeAttack*/false);

		UStateTreeState& TakeCover = Cover.AddChildState(TEXT("TakeCover"));
		UStateTreeState& Hide = Cover.AddChildState(TEXT("Hide"));
		UStateTreeState& Peek = Cover.AddChildState(TEXT("Peek"));
		UStateTreeState& NoCover = Cover.AddChildState(TEXT("NoCover"));

		// TakeCover: 달려서 엄폐 지점으로 (타깃을 보지 않고 달린다)
		AddGait(*EditorData, TakeCover, Eval, ELeeMovementGait::Run);
		TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& CoverMove = AddEqsMove(*EditorData, TakeCover, Eval, TEXT("CoverQuery"));
		CoverMove.GetInstanceData().bFaceTargetWhileMoving = false;
		CoverMove.GetInstanceData().bMoveToTargetOnQueryFail = false;
		CoverMove.GetInstanceData().MaxMoveDuration = 3.f;
		TakeCover.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Hide);
		TakeCover.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &NoCover);

		// Hide: 조준이 풀리고 잠시 뒤(또는 최대 시간) 엿보러
		TStateTreeEditorNode<FLeeStateTreeTask_HideInCover>& HideTask = Hide.AddTask<FLeeStateTreeTask_HideInCover>();
		EditorData->AddPropertyBinding(Eval, TEXT("bAimedAtByTarget"), HideTask, TEXT("bAimedAtByTarget"));
		EditorData->AddPropertyBinding(Eval, TEXT("HideMinSeconds"), HideTask, TEXT("HideMinSeconds"));
		EditorData->AddPropertyBinding(Eval, TEXT("HideMaxSeconds"), HideTask, TEXT("HideMaxSeconds"));
		EditorData->AddPropertyBinding(Eval, TEXT("MaxHideSeconds"), HideTask, TEXT("MaxHideSeconds"));
		Hide.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Peek);

		// Peek: 타깃을 보며 걸어서 가까운 사격 지점으로 → Root (바로 Attack이 골린다)
		AddGait(*EditorData, Peek, Eval, ELeeMovementGait::Walk);
		TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& PeekMove = AddEqsMove(*EditorData, Peek, Eval, TEXT("PeekQuery"));
		PeekMove.GetInstanceData().bFaceTargetWhileMoving = true;
		PeekMove.GetInstanceData().bMoveToTargetOnQueryFail = false;
		PeekMove.GetInstanceData().MaxMoveDuration = 2.5f;
		Peek.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		Peek.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);

		// NoCover: 회피 / 가드 자세 중 무작위 (가진 어빌리티만 후보)
		NoCover.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandom;
		UStateTreeState& NoCoverDodge = NoCover.AddChildState(TEXT("NoCoverDodge"));
		UStateTreeState& NoCoverGuard = NoCover.AddChildState(TEXT("NoCoverGuard"));
		{
			TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasAbility>& HasDodge = NoCoverDodge.AddEnterCondition<FLeeStateTreeCondition_SelfHasAbility>();
			HasDodge.GetInstanceData().AbilityTag = MyTags::Souls::Ability_Dodge;
			TStateTreeEditorNode<FLeeStateTreeTask_ActivateAbility>& DodgeTask = NoCoverDodge.AddTask<FLeeStateTreeTask_ActivateAbility>();
			DodgeTask.GetInstanceData().AbilityTag = MyTags::Souls::Ability_Dodge;
			DodgeTask.GetInstanceData().TimeoutSeconds = 3.f;
			DodgeTask.GetInstanceData().bUseTagPollingFallback = false;
			NoCoverDodge.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
			NoCoverDodge.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		}
		{
			TStateTreeEditorNode<FLeeStateTreeCondition_SelfHasAbility>& HasGuard = NoCoverGuard.AddEnterCondition<FLeeStateTreeCondition_SelfHasAbility>();
			HasGuard.GetInstanceData().AbilityTag = MyTags::Souls::Ability_Guard;
			TStateTreeEditorNode<FLeeStateTreeTask_ShieldGuard>& GuardTask = NoCoverGuard.AddTask<FLeeStateTreeTask_ShieldGuard>();
			GuardTask.GetInstanceData().KeepChance = 1.f;
			EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), GuardTask, TEXT("TargetActor"));
			EditorData->AddPropertyBinding(Eval, TEXT("bShouldRefreshPerfect"), GuardTask, TEXT("bShouldRefreshPerfect"));
			GuardTask.GetNode().bConsideredForCompletion = false;
			TStateTreeEditorNode<FLeeStateTreeTask_CombatWait>& GuardWait = NoCoverGuard.AddTask<FLeeStateTreeTask_CombatWait>();
			GuardWait.GetInstanceData().MinSeconds = 1.5f;
			GuardWait.GetInstanceData().MaxSeconds = 2.5f;
			EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), GuardWait, TEXT("TargetActor"));
			// 조준이 풀리면 바로 가드를 내리고 다시 판단
			AddBoolTransition(*EditorData, NoCoverGuard, Root, Eval, TEXT("bAimedAtByTarget"), false);
			NoCoverGuard.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
			NoCoverGuard.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		}
		// 두 어빌리티가 모두 없으면 NoCover 선택이 실패한다 → Root로
		NoCover.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
	}

	// --- Attack: 공격 목록에서 골라 실행 (반격·근접 우선이 있으면 그것을 먼저) → (확률로 옆걸음) → Recover ---
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_CanSelectAttack>& CanAttack = Attack.AddEnterCondition<FLeeStateTreeCondition_CanSelectAttack>();
		BindAttackInputs(*EditorData, Eval, CanAttack);

		TStateTreeEditorNode<FLeeStateTreeTask_PerformAttack>& AttackTask = Attack.AddTask<FLeeStateTreeTask_PerformAttack>();
		BindAttackInputs(*EditorData, Eval, AttackTask);

		// 26.12.03 추가 - 옆걸음을 쓰는 몹은 SidestepChance 확률로 후딜 대신 옆걸음 (앞의 전이가 먼저 검사된다)
		FStateTreeTransition& ToSidestep = Attack.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Sidestep);
		{
			TStateTreeEditorNode<FStateTreeCompareBoolCondition>& UseCond = ToSidestep.AddCondition<FStateTreeCompareBoolCondition>();
			UseCond.GetInstanceData().bRight = true;
			EditorData->AddPropertyBinding(Eval, TEXT("bUseSidestep"), UseCond, TEXT("bLeft"));
			TStateTreeEditorNode<FStateTreeRandomCondition>& RandomCond = ToSidestep.AddCondition<FStateTreeRandomCondition>();
			EditorData->AddPropertyBinding(Eval, TEXT("SidestepChance"), RandomCond, TEXT("Threshold"));
		}
		Attack.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Recover);
		AddDelayedFailToRoot(Attack, Root);
	}

	// --- 26.12.03 추가 - Sidestep: 지금 거리 그대로 타깃 둘레를 잠깐 걷는다 (반경 = 현재 중심 거리) → Root ---
	{
		AddGait(*EditorData, Sidestep, Eval, ELeeMovementGait::Walk);
		TStateTreeEditorNode<FLeeStateTreeTask_StrafeAroundTarget>& SideTask = Sidestep.AddTask<FLeeStateTreeTask_StrafeAroundTarget>();
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), SideTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(Eval, TEXT("CenterDistanceToTarget"), SideTask, TEXT("StrafeRadius"));
		SideTask.GetInstanceData().MinDuration = 0.8f;
		SideTask.GetInstanceData().MaxDuration = 1.4f;
		SideTask.GetInstanceData().DirectionChangeInterval = 10.f;

		Sidestep.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		Sidestep.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
		AddCoverTransition(Sidestep);
		AddInterruptTransitions(*EditorData, Sidestep, React, InterruptAttack, Eval, /*bIncludeAttack*/false);
	}

	// --- InterruptAttack: 끼어드는 공격만 골라 실행 → Recover (Attack과 같고 선택 범위만 다르다) ---
	{
		TStateTreeEditorNode<FLeeStateTreeCondition_CanSelectAttack>& CanAttack = InterruptAttack.AddEnterCondition<FLeeStateTreeCondition_CanSelectAttack>();
		CanAttack.GetInstanceData().bInterruptOnly = true;
		BindAttackInputs(*EditorData, Eval, CanAttack);

		TStateTreeEditorNode<FLeeStateTreeTask_PerformAttack>& AttackTask = InterruptAttack.AddTask<FLeeStateTreeTask_PerformAttack>();
		AttackTask.GetInstanceData().bInterruptOnly = true;
		BindAttackInputs(*EditorData, Eval, AttackTask);

		InterruptAttack.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Recover);
		AddDelayedFailToRoot(InterruptAttack, Root);
	}

	// --- Recover: 방금 공격의 후딜 동안 대기 (가드는 데이터 확률로). 반응·끼어드는 공격은 받는다 ---
	{
		TStateTreeEditorNode<FLeeStateTreeTask_CombatWait>& WaitTask = Recover.AddTask<FLeeStateTreeTask_CombatWait>();
		WaitTask.GetInstanceData().bUseAttackRecover = true;
		WaitTask.GetInstanceData().bEndOnTierChange = true;
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), WaitTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(Eval, TEXT("HoldMinSeconds"), WaitTask, TEXT("MinSeconds"));
		EditorData->AddPropertyBinding(Eval, TEXT("HoldMaxSeconds"), WaitTask, TEXT("MaxSeconds"));
		EditorData->AddPropertyBinding(Eval, TEXT("DistanceTier"), WaitTask, TEXT("DistanceTier"));
		AddShieldGuard(*EditorData, Recover, Eval, TEXT("HoldGuardChance"));

		Recover.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		// 후딜은 가드·회피 반응으로만 끊는다 (끼어드는 공격으로 끊으면 공격별 후딜이 무의미해진다)
		AddInterruptTransitions(*EditorData, Recover, React, InterruptAttack, Eval, /*bIncludeAttack*/false);
		AddCoverTransition(Recover); // 26.12.03 추가
	}

	// --- Maneuver: 공격할 수 없을 때 — 후퇴 / 재배치 / 접근 / 돌기 / 제자리 대기 (앞에서부터 고른다) ---
	Maneuver.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	AddInterruptTransitions(*EditorData, Maneuver, React, InterruptAttack, Eval); // 부모에 두면 모든 자식에 적용된다
	AddCoverTransition(Maneuver); // 26.12.03 추가 - 이동·대기 중 조준당하면 숨는다

	UStateTreeState& Retreat = Maneuver.AddChildState(TEXT("Retreat"));
	UStateTreeState& Reposition = Maneuver.AddChildState(TEXT("Reposition"));
	UStateTreeState& ApproachRun = Maneuver.AddChildState(TEXT("ApproachRun"));
	UStateTreeState& ApproachWalk = Maneuver.AddChildState(TEXT("ApproachWalk"));
	UStateTreeState& Strafe = Maneuver.AddChildState(TEXT("Strafe"));
	UStateTreeState& Hold = Maneuver.AddChildState(TEXT("Hold"));

	// Retreat: 스태미나가 기준 아래면 가드를 든 채 크게 돌며 물러난다 → 회복하면 다시 판단
	{
		AddBoolCondition(*EditorData, Retreat, Eval, TEXT("bShouldRetreat"), true);
		AddGait(*EditorData, Retreat, Eval, ELeeMovementGait::Walk);
		AddShieldGuard(*EditorData, Retreat, Eval, TEXT("StrafeGuardChance"));
		AddStrafe(*EditorData, Retreat, Eval, TEXT("RetreatRadius"));

		AddBoolTransition(*EditorData, Retreat, Root, Eval, TEXT("bRetreatRecovered"), true);
		Retreat.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Hold);
		Retreat.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Hold);
	}

	// Reposition: 원거리 적 — 가깝지 않으면 EQS 지점으로 타깃을 보며 걸어서 자리를 옮긴다 → Hold
	{
		AddBoolCondition(*EditorData, Reposition, Eval, TEXT("bUseReposition"), true);
		AddBoolCondition(*EditorData, Reposition, Eval, TEXT("bIsCloseTier"), false);
		AddGait(*EditorData, Reposition, Eval, ELeeMovementGait::Walk);
		TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& MoveTask = AddEqsMove(*EditorData, Reposition, Eval, TEXT("RepositionQuery"));
		MoveTask.GetInstanceData().bFaceTargetWhileMoving = true;
		MoveTask.GetInstanceData().bMoveToTargetOnQueryFail = false;
		EditorData->AddPropertyBinding(Eval, TEXT("RepositionMaxSeconds"), MoveTask, TEXT("MaxMoveDuration"));

		// 성공이든 실패(EQS 결과 없음)든 Hold로 — 실패 즉시 재배치를 다시 골라 반복하던 문제를 막는다
		Reposition.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Hold);
		Reposition.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Hold);
	}

	// ApproachRun / ApproachWalk: 근접 적 — 멀면 달리고, 중간이면 (방패를 든 채) 걸어서 플레이어 둘레 빈 지점으로 접근
	auto BuildApproach = [&](UStateTreeState& State, const TCHAR* TierProperty, ELeeMovementGait Gait, bool bWithGuard)
	{
		AddBoolCondition(*EditorData, State, Eval, TEXT("bUseApproach"), true);
		AddBoolCondition(*EditorData, State, Eval, TierProperty, true);
		AddGait(*EditorData, State, Eval, Gait);
		if (bWithGuard)
		{
			AddShieldGuard(*EditorData, State, Eval, TEXT("ApproachGuardChance"));
		}
		TStateTreeEditorNode<FLeeStateTreeTask_MoveToEQSLocation>& MoveTask = AddEqsMove(*EditorData, State, Eval, TEXT("ApproachQuery"));
		MoveTask.GetInstanceData().bFaceTargetWhileMoving = false;
		MoveTask.GetInstanceData().bMoveToTargetOnQueryFail = true;
		MoveTask.GetInstanceData().MaxMoveDuration = 30.f; // 거리 구간이 바뀌면 전이로 먼저 빠져나간다
		EditorData->AddPropertyBinding(Eval, TEXT("ApproachRequeryInterval"), MoveTask, TEXT("RequeryInterval"));

		// 거리 구간이 바뀌면 다시 고른다 (속도·가드 전환)
		AddBoolTransition(*EditorData, State, Root, Eval, TierProperty, false);
		State.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
		State.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Root);
	};
	BuildApproach(ApproachRun, TEXT("bIsFarTier"), ELeeMovementGait::Run, false);
	BuildApproach(ApproachWalk, TEXT("bIsMidTier"), ELeeMovementGait::Walk, true);

	// Strafe: 가까운데 공격할 수 없으면(토큰 없음·쿨다운) 타깃 둘레를 돈다 → Hold
	{
		AddBoolCondition(*EditorData, Strafe, Eval, TEXT("bIsCloseTier"), true);
		AddGait(*EditorData, Strafe, Eval, ELeeMovementGait::Walk);
		AddShieldGuard(*EditorData, Strafe, Eval, TEXT("StrafeGuardChance"));
		AddStrafe(*EditorData, Strafe, Eval, TEXT("StrafeRadius"));

		AddBoolTransition(*EditorData, Strafe, Root, Eval, TEXT("bIsCloseTier"), false);
		Strafe.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Hold);
		Strafe.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Hold);
	}

	// Hold: 제자리 대기 (조건 없음 = 마지막 대안). 공격할 수 있게 되면 바로 공격, 거리 구간이 바뀌면 다시 판단
	{
		TStateTreeEditorNode<FLeeStateTreeTask_CombatWait>& WaitTask = Hold.AddTask<FLeeStateTreeTask_CombatWait>();
		WaitTask.GetInstanceData().bEndOnTierChange = true;
		EditorData->AddPropertyBinding(Eval, TEXT("TargetActor"), WaitTask, TEXT("TargetActor"));
		EditorData->AddPropertyBinding(Eval, TEXT("HoldMinSeconds"), WaitTask, TEXT("MinSeconds"));
		EditorData->AddPropertyBinding(Eval, TEXT("HoldMaxSeconds"), WaitTask, TEXT("MaxSeconds"));
		EditorData->AddPropertyBinding(Eval, TEXT("DistanceTier"), WaitTask, TEXT("DistanceTier"));
		AddShieldGuard(*EditorData, Hold, Eval, TEXT("HoldGuardChance"));

		FStateTreeTransition& ToAttack = Hold.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, &Attack);
		TStateTreeEditorNode<FLeeStateTreeCondition_CanSelectAttack>& AttackCond = ToAttack.AddCondition<FLeeStateTreeCondition_CanSelectAttack>();
		BindAttackInputs(*EditorData, Eval, AttackCond);
		Hold.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Root);
	}

	// =====================================================================
	// Idle — 타깃이 없을 때 순찰 (Combat이 진입 조건으로 거부했을 때만 선택된다)
	// =====================================================================
	UStateTreeState& Idle = Root.AddChildState(TEXT("Idle"));
	Idle.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	AddGait(*EditorData, Idle, Eval, ELeeMovementGait::Walk); // 끝나지 않는 태스크 — 타깃이 생길 때까지 머문다
	AddBoolTransition(*EditorData, Idle, Root, Eval, TEXT("bHasTarget"), true);

	if (PatrolTaskClass)
	{
		UStateTreeState& PatrolMove = Idle.AddChildState(TEXT("PatrolMove"));
		UStateTreeState& PatrolWait = Idle.AddChildState(TEXT("PatrolWait"));

		// BP 태스크는 AddTask<T>로 만들 수 없어 에디터 방식대로 직접 채운다 (AddIdlePatrol과 같음)
		FStateTreeEditorNode& PatrolNode = PatrolMove.Tasks.AddDefaulted_GetRef();
		PatrolNode.ID = FGuid::NewGuid();
		PatrolNode.Node.InitializeAs<FStateTreeBlueprintTaskWrapper>();
		PatrolNode.Node.GetMutable<FStateTreeBlueprintTaskWrapper>().TaskClass = PatrolTaskClass;
		PatrolNode.InstanceObject = NewObject<UObject>(EditorData, PatrolTaskClass.Get(), NAME_None, RF_Transactional);
		EditorData->AddPropertyBinding(Eval, TEXT("PatrolTag"), PatrolNode, TEXT("PatrolTag")); // 순찰 태그는 데이터 에셋 값

		TStateTreeEditorNode<FStateTreeMoveToTask>& MoveTask = PatrolMove.AddTask<FStateTreeMoveToTask>();
		EditorData->AddPropertyBinding(PatrolNode, TEXT("NextPatrolLocation"), MoveTask, TEXT("Destination"));
		PatrolMove.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &PatrolWait);
		PatrolMove.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &PatrolWait);

		TStateTreeEditorNode<FLeeStateTreeTask_CombatWait>& WaitTask = PatrolWait.AddTask<FLeeStateTreeTask_CombatWait>();
		EditorData->AddPropertyBinding(Eval, TEXT("PatrolWaitSeconds"), WaitTask, TEXT("MinSeconds"));
		EditorData->AddPropertyBinding(Eval, TEXT("PatrolWaitSeconds"), WaitTask, TEXT("MaxSeconds"));
		PatrolWait.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &PatrolMove);
	}

	// --- 컴파일 + 저장 ---
	FStateTreeCompilerLog Log;
	if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] BuildSharedEnemyCombatTree: 컴파일 실패: %s"), *AssetName);
		return nullptr;
	}

	FAssetRegistryModule::AssetCreated(StateTree);
	Package->MarkPackageDirty();
	const FString FileName = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] BuildSharedEnemyCombatTree: 저장 실패: %s"), *FileName);
		return nullptr;
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeAuthoring] 공용 전투 트리 생성 완료: %s"), *PackageName);
	return StateTree;
}
#pragma endregion

#else // WITH_EDITOR

bool ULeeStateTreeAuthoringLibrary::AddHitReactState(UStateTree*, FName, FName)
{
	return false;
}

bool ULeeStateTreeAuthoringLibrary::AddBossDodgeState(UStateTree*, FName)
{
	return false;
}

UEnvQuery* ULeeStateTreeAuthoringLibrary::BuildRangedPositionQuery(const FString&, const FString&, ELeeRangedQueryKind,
	TSubclassOf<UEnvQueryContext>, float, float, float)
{
	return nullptr;
}

UStateTree* ULeeStateTreeAuthoringLibrary::BuildSharedEnemyCombatTree(const FString&, const FString&, TSubclassOf<UStateTreeTaskBlueprintBase>)
{
	return nullptr;
}

bool ULeeStateTreeAuthoringLibrary::AddIdlePatrol(UStateTree*, TSubclassOf<UStateTreeTaskBlueprintBase>, FName, float)
{
	return false;
}

int32 ULeeStateTreeAuthoringLibrary::AddApproachTierTransitions(UStateTree*)
{
	return -1;
}

bool ULeeStateTreeAuthoringLibrary::AddGuardStrafeHold(UStateTree*, float, float, float, float)
{
	return false;
}

bool ULeeStateTreeAuthoringLibrary::AddRetreatHold(UStateTree*, float, float, float, float, float)
{
	return false;
}

int32 ULeeStateTreeAuthoringLibrary::AddRepositionHold(UStateTree*, float, float)
{
	return -1;
}

bool ULeeStateTreeAuthoringLibrary::AddAttackRecover(UStateTree*, float, float)
{
	return false;
}

bool ULeeStateTreeAuthoringLibrary::AddPriorityCloseAttack(UStateTree*, float, float)
{
	return false;
}

int32 ULeeStateTreeAuthoringLibrary::UseOpenSpotApproach(UStateTree*, UEnvQuery*, float)
{
	return -1;
}

FString ULeeStateTreeAuthoringLibrary::DescribeEnvQuery(UEnvQuery*)
{
	return FString();
}

bool ULeeStateTreeAuthoringLibrary::AddRangedRepositionFilters(UEnvQuery*, float, float)
{
	return false;
}

FString ULeeStateTreeAuthoringLibrary::MakeVersionedAssetName(const FString&, const FString&)
{
	return FString();
}

UStateTree* ULeeStateTreeAuthoringLibrary::BuildEnemyCombatStateTree(const FString&, const FString&, const FLeeEnemyTreeBuildConfig&)
{
	return nullptr;
}

#endif // WITH_EDITOR

#pragma region 26.09.22 추가 - 파이썬 호출용 FName 버전
namespace
{
	/** FName을 태그로 변환한다. 비어 있으면 빈 태그를, 등록되지 않은 이름이면 경고 후 빈 태그를 반환한다 */
	bool ResolveTagName(FName TagName, FGameplayTag& OutTag, bool& bOutHadError)
	{
		OutTag = FGameplayTag();
		if (TagName.IsNone())
		{
			return true;   // 지정하지 않은 것은 정상
		}

		OutTag = FGameplayTag::RequestGameplayTag(TagName, /*ErrorIfNotFound*/ false);
		if (!OutTag.IsValid())
		{
			UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] 등록되지 않은 태그입니다: %s"), *TagName.ToString());
			bOutHadError = true;
			return false;
		}
		return true;
	}
}

// 파이썬에서 호출하기 위한 FName 진입점. 이름을 태그로 바꿔 구조체 버전에 넘긴다.
UStateTree* ULeeStateTreeAuthoringLibrary::BuildEnemyCombatStateTreeByTagNames(
	const FString& PackagePath,
	const FString& BaseAssetName,
	bool bCanRangedAttack,
	FName LightAttackTagName,
	FName HeavyAttackTagName,
	FName RangedAttackTagName,
	FName TargetVulnerableTagName,
	bool bUseGuardStrafe,
	float RangedCloseRetreatRadius,
	float RangedMinFireInterval,
	FName RangedCooldownTagName,
	UEnvQuery* RangedRepositionQuery,
	FName GuardStyleName,
	float GuardChance,
	float PerfectGuardChance,
	float PerfectGuardLeadTime,
	float RetreatStaminaRatio,
	FName CounterAttackTagName,
	FName AoeSelfTagName,
	FName AoeSelfCooldownTagName,
	float AoeSelfMaxDistance,
	FName AoeTargetTagName,
	FName AoeTargetCooldownTagName)
{
	bool bHadError = false;

	FLeeEnemyTreeBuildConfig Config;
	Config.bCanRangedAttack = bCanRangedAttack;
	Config.bUseGuardStrafe = bUseGuardStrafe;
	Config.RangedCloseRetreatRadius = RangedCloseRetreatRadius;
	Config.RangedMinFireInterval = RangedMinFireInterval;
	Config.RangedRepositionQuery = RangedRepositionQuery;
	ResolveTagName(RangedCooldownTagName, Config.RangedCooldownTag, bHadError);
	ResolveTagName(LightAttackTagName, Config.LightAttackAbilityTag, bHadError);
	ResolveTagName(HeavyAttackTagName, Config.HeavyAttackAbilityTag, bHadError);
	ResolveTagName(RangedAttackTagName, Config.RangedAttackAbilityTag, bHadError);
	ResolveTagName(TargetVulnerableTagName, Config.TargetVulnerableTag, bHadError);

	// 26.11.08 추가 - 가드 성향 (이름이 비어 있으면 None)
	Config.GuardChance = GuardChance;
	Config.PerfectGuardChance = PerfectGuardChance;
	Config.PerfectGuardLeadTime = PerfectGuardLeadTime;
	Config.RetreatStaminaRatio = RetreatStaminaRatio;
	ResolveTagName(CounterAttackTagName, Config.CounterAttackAbilityTag, bHadError);

	// 26.11.10 추가 - AOE 공격 (이름이 비어 있으면 해당 상태를 만들지 않음)
	ResolveTagName(AoeSelfTagName, Config.AoeSelfAbilityTag, bHadError);
	ResolveTagName(AoeSelfCooldownTagName, Config.AoeSelfCooldownTag, bHadError);
	ResolveTagName(AoeTargetTagName, Config.AoeTargetAbilityTag, bHadError);
	ResolveTagName(AoeTargetCooldownTagName, Config.AoeTargetCooldownTag, bHadError);
	Config.AoeSelfMaxDistance = AoeSelfMaxDistance;

	if (!GuardStyleName.IsNone())
	{
		const UEnum* StyleEnum = StaticEnum<ELeeEnemyGuardStyle>();
		const int64 StyleValue = StyleEnum->GetValueByNameString(GuardStyleName.ToString());
		if (StyleValue == INDEX_NONE)
		{
			UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] 알 수 없는 GuardStyle 이름입니다: %s (None/Reactive/ShieldFocused/MagicShield)"), *GuardStyleName.ToString());
			bHadError = true;
		}
		else
		{
			Config.GuardStyle = static_cast<ELeeEnemyGuardStyle>(StyleValue);
		}
	}

	// 태그 하나라도 잘못되면 만들지 않는다. 잘못된 태그로 생성하면
	// 에셋은 멀쩡해 보이는데 런타임에 어빌리티를 못 찾아 원인 추적이 어려워진다.
	if (bHadError)
	{
		UE_LOG(LogTemp, Error, TEXT("[LeeAuthoring] 태그 오류로 생성을 중단했습니다: %s"), *BaseAssetName);
		return nullptr;
	}

	return BuildEnemyCombatStateTree(PackagePath, BaseAssetName, Config);
}
#pragma endregion
