// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeStateTreeEvaluator_CombatContext.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "StateTreeExecutionContext.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"
#include "GAS_Project/AAI/LeeTargetSelectionComponent.h"
#include "GAS_Project/AAI/LeeEnemyCombatData.h"
#include "GAS_Project/AAI/Token/LeeAttackTokenComponent.h"
#include "GAS_Project/AAI/Token/LeeAttackerProfileComponent.h"
#include "GAS_Project/ACharacter/LeeTargetLockTargetComponent.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeGameplayAbility_Guard.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AWeapons/LeeArrowProjectile.h"
#include "EngineUtils.h"

namespace
{
	// 락온/피니셔와 동일한 기준점 규칙: ULeeTargetLockTargetComponent 우선, 없으면 액터 위치
	FVector GetFocusLocation(const AActor* Actor)
	{
		if (!Actor)
		{
			return FVector::ZeroVector;
		}

		if (const ULeeTargetLockTargetComponent* FocusComp = ULeeTargetLockTargetComponent::FindTargetLockTargetComponent(Actor))
		{
			return FocusComp->GetFocusLocation();
		}

		return Actor->GetActorLocation();
	}

	// ACharacter면 스케일 적용된 캡슐 반경, 아니면 0
	float GetCapsuleRadius(const AActor* Actor)
	{
		const ACharacter* Character = Cast<ACharacter>(Actor);
		return (Character && Character->GetCapsuleComponent()) ? Character->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
	}
}

// 매 프레임: 자신 스탯 비율 → 타겟 조회(ULeeTargetSelectionComponent가 유일한 권위) → 거리/각도/티어 계산
void FLeeStateTreeEvaluator_CombatContext::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);

	if (!Data.Actor)
	{
		return;
	}

	// 26.12.02 추가 - 적별 전투 데이터가 있으면 이 평가기의 파라미터를 덮어쓰고 공용 트리용 출력을 채운다
	const AActor* CombatDataOwner = Data.AIController ? static_cast<const AActor*>(Data.AIController.Get()) : Data.Actor.Get();
	const ULeeEnemyCombatData* CombatData = ULeeEnemyCombatData::FindForActor(CombatDataOwner);
	ApplyCombatData(Data, CombatData);

	// 자신 스태미나/체력 비율 (ULeeGameplayAbility_AttackMelee/_Guard와 동일하게 GetNumericAttribute 사용)
	if (UAbilitySystemComponent* SelfASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor))
	{
		const float MaxStamina = SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetMaxStaminaAttribute());
		const float Stamina = SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute());
		Data.SelfStaminaRatio = MaxStamina > 0.f ? (Stamina / MaxStamina) : 1.f;

		const float MaxHealth = SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetMaxHealthAttribute());
		const float Health = SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetHealthAttribute());
		Data.SelfHealthRatio = MaxHealth > 0.f ? (Health / MaxHealth) : 1.f;
	}

	// 26.12.02 추가 - 스태미나 후퇴 판정 (기준 0이면 물러나지 않음)
	Data.bShouldRetreat = Data.RetreatStaminaRatio > 0.f && Data.SelfStaminaRatio < Data.RetreatStaminaRatio;
	Data.bRetreatRecovered = Data.SelfStaminaRatio >= Data.RetreatRecoverStaminaRatio;

	// 자신의 공격 프로필 — Linked Asset 파라미터가 프로퍼티 경로(예: AttackerProfileComponent.LightAttack)로 바로 참조할 수 있도록 출력
	Data.AttackerProfileComponent = ULeeAttackerProfileComponent::FindAttackerProfileComponent(Data.Actor);

	// 타겟 조회 — 판단은 하지 않는다, ULeeTargetSelectionComponent의 결론을 그대로 옮긴다
#pragma region 26.09.23 수정 - 컴포넌트를 AI 컨트롤러와 폰 양쪽에서 찾도록 확장
	// 기존에는 AI 컨트롤러에서만 찾았는데, GameFeature 액션이 이 컴포넌트를 폰에 붙이는
	// 구성이면 FindComponentByClass가 해당 액터만 뒤지므로 항상 null이 되었다.
	// 그 결과 TargetActor가 비어 모든 거리 티어가 false가 되고, AI가 전투 상태로
	// 진입하지 못한 채 Idle에 머무는 버그가 있었다(26.09.23).
	// 어느 쪽에 붙어 있든 동작하도록 컨트롤러 → 폰 순서로 찾는다.
	const ULeeTargetSelectionComponent* SelectionComp =
		ULeeTargetSelectionComponent::FindTargetSelectionComponent(Data.AIController);
	if (!SelectionComp && Data.AIController)
	{
		SelectionComp = ULeeTargetSelectionComponent::FindTargetSelectionComponent(Data.AIController->GetPawn());
	}
#pragma endregion
	Data.TargetActor = SelectionComp ? SelectionComp->GetCurrentTarget() : nullptr;
	Data.bHasTarget = Data.TargetActor != nullptr;

	if (!Data.TargetActor)
	{
		Data.AttackTokenComponent = nullptr;
		Data.CachedTargetForTokenLookup = nullptr;
		Data.DistanceToTarget = 0.f;
		Data.AngleToTarget = 0.f;
		Data.bIsTargetInFront = false;
		Data.bIsCloseTier = false;
		Data.bIsMidTier = false;
		Data.bIsFarTier = false;
		Data.bIsAttackSuppressed = false;
		// 26.11.08 추가 - 타깃이 없으면 가드 위협도 없다
		Data.GuardThreat.Reset();
		Data.bGuardThreatActive = false;
		Data.bShouldGuardNow = false;
		Data.bShouldRefreshPerfect = false;
		Data.bShouldDodgeNow = false;
		// 26.12.03 추가 - 타깃이 없으면 조준당할 일도 없다
		Data.bAimedAtByTarget = false;
		Data.bShouldTakeCover = false;
		Data.AimNoticedTime = -1.0;
		Data.bCoverRolled = false;
		Data.CenterDistanceToTarget = 0.f;
		return;
	}

	// 타겟이 바뀐 프레임에만 AttackTokenComponent 재해석
	if (Data.CachedTargetForTokenLookup != Data.TargetActor)
	{
		Data.AttackTokenComponent = ULeeAttackTokenComponent::FindAttackTokenComponent(Data.TargetActor);
		Data.CachedTargetForTokenLookup = Data.TargetActor;
	}

	// 거리: 캡슐 반경을 뺀 표면-표면 거리, bUse2DDistance면 Z 무시
	FVector SelfLocation = GetFocusLocation(Data.Actor);
	FVector TargetLocation = GetFocusLocation(Data.TargetActor);
	if (Data.bUse2DDistance)
	{
		SelfLocation.Z = 0.f;
		TargetLocation.Z = 0.f;
	}

	const float RawDistance = FVector::Dist(SelfLocation, TargetLocation);
	const float SelfRadius = GetCapsuleRadius(Data.Actor);
	const float TargetRadius = GetCapsuleRadius(Data.TargetActor);
	Data.DistanceToTarget = FMath::Max(0.f, RawDistance - SelfRadius - TargetRadius);
	// 26.12.03 추가 - 옆걸음이 지금 거리 그대로 돌도록 중심 사이 거리도 내보낸다
	Data.CenterDistanceToTarget = RawDistance;

	// 각도: 자신 정면 기준 수평(2D) 부호 있는 각도. 전방 반구(±90도) 판정
	const FVector SelfForward = Data.Actor->GetActorForwardVector().GetSafeNormal2D();
	const FVector ToTarget = (TargetLocation - SelfLocation).GetSafeNormal2D();
	const float SignedAngleRad = FMath::Atan2(
		FVector::CrossProduct(SelfForward, ToTarget).Z,
		FVector::DotProduct(SelfForward, ToTarget));
	Data.AngleToTarget = FMath::RadiansToDegrees(SignedAngleRad);
	Data.bIsTargetInFront = FMath::Abs(Data.AngleToTarget) <= 90.f;

	// 히스테리시스 상태 머신 (P0-6) — CurrentTier: 0=Close, 1=Mid, 2=Far
	switch (Data.CurrentTier)
	{
	case 1: // Mid
		if (Data.DistanceToTarget <= Data.CloseEnterDistance)
		{
			Data.CurrentTier = 0;
		}
		else if (Data.DistanceToTarget >= Data.FarEnterDistance)
		{
			Data.CurrentTier = 2;
		}
		break;
	case 0: // Close
		if (Data.DistanceToTarget >= Data.CloseExitDistance)
		{
			Data.CurrentTier = 1;
		}
		break;
	case 2: // Far
		if (Data.DistanceToTarget <= Data.FarExitDistance)
		{
			Data.CurrentTier = 1;
		}
		break;
	default:
		Data.CurrentTier = 1;
		break;
	}

	Data.bIsCloseTier = (Data.CurrentTier == 0);
	Data.bIsMidTier = (Data.CurrentTier == 1);
	Data.bIsFarTier = (Data.CurrentTier == 2);
	Data.DistanceTier = Data.CurrentTier;

	// 디버그/애니용 참고 값 — 현재 어택 토큰을 하나도 Claim할 수 없는 상태인지 (StateTree 판정에는 쓰지 않는다)
	Data.bIsAttackSuppressed = false;
	if (Data.AttackTokenComponent && Data.AttackerProfileComponent)
	{
		TArray<FLeeAttackReservationConfig> Candidates;
		Candidates.Add(Data.AttackerProfileComponent->LightAttack);
		Candidates.Add(Data.AttackerProfileComponent->HeavyAttack);
		if (Data.AttackerProfileComponent->bCanRangedAttack)
		{
			Candidates.Add(Data.AttackerProfileComponent->RangedAttack);
		}
		Data.bIsAttackSuppressed = !Data.AttackTokenComponent->CanClaimAny(Data.Actor, Candidates);
	}

	// 26.11.08 추가 - 반응 가드: 플레이어 공격의 다음 타격 시점을 보고 가드/퍼펙트 여부를 정한다
	// 26.12.01 수정 - 회피·퍼펙트 회피와 연속 공격 확률 상승을 함께 판정한다 (가드·회피 확률이 모두 0이면 감지하지 않음)
	FLeeReactionSettings Settings;
	Settings.GuardChance = Data.GuardChance;
	Settings.PerfectGuardChance = Data.PerfectGuardChance;
	Settings.PerfectGuardLeadTime = Data.PerfectGuardLeadTime;
	Settings.DodgeChance = Data.DodgeChance;
	Settings.PerfectDodgeChance = Data.PerfectDodgeChance;
	Settings.DodgeLeadTime = Data.DodgeLeadTime;
	Settings.PerfectDodgeLeadTime = Data.PerfectDodgeLeadTime;
	Settings.MissChanceMultiplier = Data.MissChanceMultiplier;
	Settings.MaxReactChance = Data.MaxReactChance;
	Settings.MissResetTime = Data.MissResetTime;
	Settings.HitReactEscapeMinHits = Data.HitReactEscapeMinHits;
	Settings.HitReactEscapeMaxHits = Data.HitReactEscapeMaxHits;

	// "반응 못한 타격"은 근접 거리에서, 가드·회피 중이 아닐 때 본 공격만 센다 (이미 막고 있는 타격은 확률을 올리지 않음)
	const UAbilitySystemComponent* OwnerASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor);
	const bool bAlreadyDefending = OwnerASC
		&& (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Guard_Active)
			|| OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Dodge_Active));
	const bool bCountMiss = Data.bIsCloseTier && !bAlreadyDefending;

	// 26.12.02 추가 - 그로기·공격 중에는 가드·회피가 실행되지 않으므로 추첨하지 않는다 (확률만 올린다)
	// 경직 중에는 경직 탈출 타수에 도달한 뒤부터만 추첨한다 (LeeGuardThreat::Update)
	// 공중·쓰러짐은 가드·회피가 막히고, 경직을 끊으면 안 되는 상태라 추첨하지 않는다
	const bool bCanReact = OwnerASC
		&& !OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy)
		&& !OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Attack_Attacking)
		&& !OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Airborne)
		&& !OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Downed);
	const bool bInHitReact = OwnerASC && OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_HitReact);

	const double Now = Data.Actor->GetWorld() ? Data.Actor->GetWorld()->GetTimeSeconds() : 0.0;
	const FLeeGuardThreatResult Threat = (Data.GuardChance + Data.DodgeChance > 0.f)
		? LeeGuardThreat::Update(Data.GuardThreat, Data.TargetActor, Settings, Now, bCountMiss, bCanReact, bInHitReact)
		: FLeeGuardThreatResult();

	// 26.12.02 추가 - 경직 탈출: 경직 중 가드·회피가 뽑히면 경직 어빌리티를 취소해 바로 가드·회피할 수 있게 한다
	if (Threat.bEscapedHitReact)
	{
		if (UAbilitySystemComponent* EscapeASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor))
		{
			const FGameplayTagContainer HitReactionTags(MyTags::Souls::Ability_HitReaction);
			EscapeASC->CancelAbilities(&HitReactionTags);
		}
		UE_LOG(LogLee, Log, TEXT("[HitReactAI] %s 경직 탈출 (경직 중 %d타째) → 경직 취소"),
			*GetNameSafe(Data.Actor), Data.GuardThreat.EscapeHitsNeeded);
	}
	Data.bGuardThreatActive = Threat.bThreatActive;
	Data.bShouldGuardNow = Threat.bShouldGuardNow;
	Data.bShouldRefreshPerfect = Threat.bShouldRefreshPerfect;
	Data.bShouldDodgeNow = Threat.bShouldDodgeNow;
	Data.CurrentReactChance = Threat.ReactChance;

	// 26.12.01 추가 - 판정 구간마다 추첨 결과를 남긴다 (PIE에서 확률 상승 확인용, Log 수준)
	if (Threat.bRolledThisTick && Data.bIsCloseTier)
	{
		const FLeeGuardThreatState& Rolled = Data.GuardThreat;
		const TCHAR* Choice = Rolled.bGuardRolled
			? (Rolled.bPerfectRolled ? TEXT("퍼펙트 가드") : TEXT("가드"))
			: Rolled.bDodgeRolled
				? (Rolled.bPerfectDodgeRolled ? TEXT("퍼펙트 회피") : TEXT("회피"))
				: TEXT("반응 안 함");
		UE_LOG(LogLee, Log, TEXT("[HitReactAI] %s 반응 확률 %.0f%% → %s (다음 구간 연속 미반응 %d회)"),
			*GetNameSafe(Data.Actor), Threat.ReactChance * 100.f, Choice, Rolled.MissCount);
	}
	else if (Threat.bSkippedThisTick && Data.bIsCloseTier)
	{
		UE_LOG(LogLee, Log, TEXT("[HitReactAI] %s 행동 불가(경직·그로기·공격 중) → 추첨 안 함 (다음 구간 연속 미반응 %d회)"),
			*GetNameSafe(Data.Actor), Data.GuardThreat.MissCount);
	}

	// 26.11.25 추가 - 퍼펙트로 정해진 타격 직전이고 이미 가드 중이면, GA_Guard의 퍼펙트 판정 시간을 다시 연다.
	// 평가기에서 직접 보내므로 어떤 가드 태스크(반응 가드·방패 가드)를 쓰는 트리든 바인딩 없이 동작한다.
	if (Data.bShouldRefreshPerfect && Data.Actor)
	{
		UAbilitySystemComponent* SelfASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor);
		if (SelfASC && SelfASC->HasMatchingGameplayTag(MyTags::Souls::Status_Guard_Active))
		{
			FGameplayEventData Payload;
			Payload.EventTag = MyTags::Souls::Event_Guard_RefreshPerfectWindow;
			Payload.Instigator = Data.TargetActor;
			Payload.Target = Data.Actor;
			UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Data.Actor, MyTags::Souls::Event_Guard_RefreshPerfectWindow, Payload);
		}
	}

	// 26.12.03 추가 - 원거리 몹 엄폐 판단 (데이터에서 켠 몹만)
	UpdateCoverDecision(Data, CombatData, OwnerASC, Now);
}

// 26.12.03 추가 - 타깃이 나를 조준 중인가:
// ① 활 조준 태그 + 조준 방향 원뿔 안 + 타깃 눈→내 몸 시야가 트임, 또는 ② 타깃이 쏜 화살이 1초 안에 내 몸 근처(150cm)를 지나감
bool FLeeStateTreeEvaluator_CombatContext::IsAimedAtByTarget(const AActor* Self, const AActor* Target, float AimConeDeg, bool& bOutByArrow)
{
	bOutByArrow = false;
	const APawn* TargetPawn = Cast<APawn>(Target);
	if (!Self || !TargetPawn)
	{
		return false;
	}

	const FVector SelfChest = Self->GetActorLocation() + FVector(0.f, 0.f, 40.f);

	// ① 활 조준 중이고 조준 방향이 나를 향함
	const UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<APawn*>(TargetPawn));
	if (TargetASC && TargetASC->HasMatchingGameplayTag(MyTags::Souls::Ability_Type_Action_BowAim))
	{
		const FVector Eye = TargetPawn->GetPawnViewLocation();
		const FVector AimDir = TargetPawn->GetBaseAimRotation().Vector();
		const FVector ToSelf = (SelfChest - Eye).GetSafeNormal();
		const float CosCone = FMath::Cos(FMath::DegreesToRadians(AimConeDeg));
		if (FVector::DotProduct(AimDir, ToSelf) >= CosCone)
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(LeeAimLineOfSight), false, Target);
			Params.AddIgnoredActor(Self);
			const bool bBlocked = Self->GetWorld()->LineTraceTestByChannel(Eye, SelfChest, ECC_Visibility, Params);
			if (!bBlocked)
			{
				return true;
			}
		}
	}

	// ② 타깃이 쏜 화살이 곧 내 근처를 지나감 (속사는 조준 태그가 없어서 화살로 감지)
	for (TActorIterator<ALeeArrowProjectile> It(Self->GetWorld()); It; ++It)
	{
		const ALeeArrowProjectile* Arrow = *It;
		if (!Arrow || Arrow->GetInstigator() != TargetPawn)
		{
			continue;
		}
		const FVector Velocity = Arrow->GetVelocity();
		const float SpeedSq = Velocity.SizeSquared();
		if (SpeedSq < 100.f * 100.f)
		{
			continue;
		}
		// 가장 가까워지는 시각·거리
		const FVector ToSelf = SelfChest - Arrow->GetActorLocation();
		const float TimeToClosest = FVector::DotProduct(ToSelf, Velocity) / SpeedSq;
		if (TimeToClosest < 0.f || TimeToClosest > 1.0f)
		{
			continue;
		}
		const FVector Closest = Arrow->GetActorLocation() + Velocity * TimeToClosest;
		if (FVector::DistSquared(Closest, SelfChest) <= 150.f * 150.f)
		{
			bOutByArrow = true;
			return true;
		}
	}
	return false;
}

// 26.12.03 추가 - 엄폐 판단: 조준을 알아챈 뒤 반응 시간이 지나고, 이번 기회의 확률 추첨을 통과하고, 쿨다운이 지났으면 숨으러 간다.
// 엄폐 상태(Status.AI.InCover)인 동안은 쿨다운 기준 시각을 계속 갱신한다 → 엄폐가 끝난 뒤부터 쿨다운을 센다
void FLeeStateTreeEvaluator_CombatContext::UpdateCoverDecision(FInstanceDataType& Data, const ULeeEnemyCombatData* CombatData,
	const UAbilitySystemComponent* OwnerASC, double Now)
{
	Data.bUseCover = CombatData && CombatData->bUseCover && CombatData->CoverQuery;
	Data.bShouldTakeCover = false;
	if (!Data.bUseCover || !OwnerASC)
	{
		Data.bAimedAtByTarget = false;
		return;
	}

	bool bByArrow = false;
	Data.bAimedAtByTarget = IsAimedAtByTarget(Data.Actor, Data.TargetActor, CombatData->AimConeDeg, bByArrow);

	// 엄폐 중: 쿨다운 기준 시각 갱신, 다음 기회는 엄폐가 끝난 뒤 새로 추첨
	if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_AI_InCover))
	{
		Data.LastInCoverTime = Now;
		Data.bCoverRolled = false;
		Data.AimNoticedTime = -1.0;
		return;
	}

	if (!Data.bAimedAtByTarget)
	{
		Data.AimNoticedTime = -1.0;
		return;
	}

	// 처음 알아챈 순간: 반응 시간을 정한다 (화살은 바로)
	if (Data.AimNoticedTime < 0.0)
	{
		Data.AimNoticedTime = Now;
		Data.bAimByArrow = bByArrow;
		Data.CoverReactionDelay = bByArrow ? 0.f : FMath::FRandRange(CombatData->CoverReactionMin, FMath::Max(CombatData->CoverReactionMin, CombatData->CoverReactionMax));
	}

	const bool bReactionDone = (Now - Data.AimNoticedTime) >= Data.CoverReactionDelay;
	const bool bCooldownDone = (Now - Data.LastInCoverTime) >= CombatData->CoverCooldown;
	if (!bReactionDone || !bCooldownDone)
	{
		return;
	}

	// 숨을 기회마다 한 번 추첨 (실패하면 엄폐가 끝나거나 조준이 풀릴 때까지 다시 굴리지 않음)
	if (!Data.bCoverRolled)
	{
		Data.bCoverRolled = true;
		Data.bCoverAccepted = FMath::FRand() < CombatData->CoverChance;
		UE_LOG(LogLee, Log, TEXT("[CoverAI] %s 조준 감지(%s) → %s (확률 %.0f%%)"), *GetNameSafe(Data.Actor),
			Data.bAimByArrow ? TEXT("날아오는 화살") : TEXT("활 조준"), Data.bCoverAccepted ? TEXT("엄폐") : TEXT("버팀"), CombatData->CoverChance * 100.f);
	}
	Data.bShouldTakeCover = Data.bCoverAccepted;
}

// 26.12.02 추가 - 적별 전투 데이터 값을 평가기 파라미터와 공용 트리용 출력에 옮긴다 (데이터가 없으면 트리에 넣은 값을 그대로 쓴다)
void FLeeStateTreeEvaluator_CombatContext::ApplyCombatData(FInstanceDataType& Data, const ULeeEnemyCombatData* CombatData)
{
	if (!CombatData)
	{
		return;
	}

	// 거리 구간
	Data.CloseEnterDistance = CombatData->CloseEnterDistance;
	Data.CloseExitDistance = CombatData->CloseExitDistance;
	Data.FarEnterDistance = CombatData->FarEnterDistance;
	Data.FarExitDistance = CombatData->FarExitDistance;

	// 방어 반응
	Data.GuardChance = CombatData->GuardChance;
	Data.PerfectGuardChance = CombatData->PerfectGuardChance;
	Data.PerfectGuardLeadTime = CombatData->PerfectGuardLeadTime;
	Data.DodgeChance = CombatData->DodgeChance;
	Data.PerfectDodgeChance = CombatData->PerfectDodgeChance;
	Data.DodgeLeadTime = CombatData->DodgeLeadTime;
	Data.PerfectDodgeLeadTime = CombatData->PerfectDodgeLeadTime;
	Data.MissChanceMultiplier = CombatData->MissChanceMultiplier;
	Data.MaxReactChance = CombatData->MaxReactChance;
	Data.MissResetTime = CombatData->MissResetTime;
	Data.HitReactEscapeMinHits = CombatData->HitReactEscapeMinHits;
	Data.HitReactEscapeMaxHits = CombatData->HitReactEscapeMaxHits;

	// 이동·대기
	Data.WalkSpeed = CombatData->WalkSpeed;
	Data.RunSpeed = CombatData->RunSpeed;
	Data.ApproachQuery = CombatData->ApproachQuery;
	Data.ApproachRequeryInterval = CombatData->ApproachRequeryInterval;
	Data.ApproachGuardChance = CombatData->ApproachGuardChance;
	Data.RepositionQuery = CombatData->RepositionQuery;
	Data.RepositionMaxSeconds = CombatData->RepositionMaxSeconds;
	Data.bUseReposition = CombatData->RepositionQuery != nullptr;
	Data.bUseApproach = !Data.bUseReposition;
	Data.StrafeRadius = CombatData->StrafeRadius;
	Data.StrafeMinSeconds = CombatData->StrafeMinSeconds;
	Data.StrafeMaxSeconds = CombatData->StrafeMaxSeconds;
	Data.StrafeDirectionChangeInterval = CombatData->StrafeDirectionChangeInterval;
	Data.StrafeGuardChance = CombatData->StrafeGuardChance;
	Data.HoldMinSeconds = CombatData->HoldMinSeconds;
	Data.HoldMaxSeconds = CombatData->HoldMaxSeconds;
	Data.HoldGuardChance = CombatData->HoldGuardChance;
	Data.RetreatStaminaRatio = CombatData->RetreatStaminaRatio;
	Data.RetreatRecoverStaminaRatio = CombatData->RetreatRecoverStaminaRatio;
	Data.RetreatRadius = CombatData->RetreatRadius;
	Data.ShieldStrafeRadius = CombatData->ShieldStrafeRadius;

	// 순찰
	Data.PatrolTag = CombatData->PatrolTag;
	Data.PatrolWaitSeconds = CombatData->PatrolWaitSeconds;

	// 26.12.03 추가 - 엄폐·옆걸음
	Data.CoverQuery = CombatData->CoverQuery;
	Data.PeekQuery = CombatData->PeekQuery;
	Data.HideMinSeconds = CombatData->HideMinSeconds;
	Data.HideMaxSeconds = CombatData->HideMaxSeconds;
	Data.MaxHideSeconds = CombatData->MaxHideSeconds;
	Data.SidestepChance = CombatData->SidestepChance;
	Data.bUseSidestep = CombatData->SidestepChance > 0.f;
}

// 26.11.08 추가 - 퍼펙트를 노리는 설정인데 리드 타임이 GA_Guard의 퍼펙트 판정 시간 이상이면 퍼펙트가 절대 나오지 않으므로 경고한다
void FLeeStateTreeEvaluator_CombatContext::TreeStart(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (Data.PerfectGuardChance <= 0.f || !Data.Actor)
	{
		return;
	}

	const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor);
	if (!ASC)
	{
		return;
	}

	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		const ULeeGameplayAbility_Guard* Guard = Cast<ULeeGameplayAbility_Guard>(Spec.Ability);
		if (Guard && Data.PerfectGuardLeadTime >= Guard->GetPerfectGuardWindow())
		{
			UE_LOG(LogLee, Warning, TEXT("[LeeCombatContext] %s: PerfectGuardLeadTime(%.2f)이 GA_Guard의 PerfectGuardWindow(%.2f) 이상이라 퍼펙트 가드가 나오지 않습니다."),
				*GetNameSafe(Data.Actor), Data.PerfectGuardLeadTime, Guard->GetPerfectGuardWindow());
		}
	}
}
