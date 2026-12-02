// 26.12.02 신규 - 공용 적 StateTree 노드: 공격 선택·수행, 대기, 어빌리티 보유 조건

#include "LeeStateTreeNodes_Combat.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "StateTreeExecutionContext.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/AAI/LeeEnemyCombatData.h"
#include "GAS_Project/AAI/StateTree/LeeAbilityEndListener.h"
#include "GAS_Project/AAI/Token/LeeAttackerProfileComponent.h"

namespace
{
	// 정면 기준 타깃까지의 각도가 허용치 안인가
	bool IsFacing(const AActor* Self, const AActor* Target, float ToleranceDeg)
	{
		if (!Self || !Target)
		{
			return true;
		}
		const FVector Forward = Self->GetActorForwardVector().GetSafeNormal2D();
		const FVector ToTarget = (Target->GetActorLocation() - Self->GetActorLocation()).GetSafeNormal2D();
		return FVector::DotProduct(Forward, ToTarget) >= FMath::Cos(FMath::DegreesToRadians(ToleranceDeg));
	}
}

// ---------------------------------------------------------------------------
// Lee Can Select Attack
// ---------------------------------------------------------------------------

// 공격 목록 중 지금 쓸 수 있는 공격이 하나라도 있으면 통과
bool FLeeStateTreeCondition_CanSelectAttack::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const ULeeAttackerProfileComponent* Profile = ULeeAttackerProfileComponent::FindAttackerProfileComponent(Data.Actor);
	const ULeeEnemyCombatData* CombatData = ULeeEnemyCombatData::FindForActor(Data.Actor);
	if (!Profile || !CombatData || !Data.TargetActor)
	{
		return false;
	}
	return Profile->SelectAttack(*CombatData, Data.TargetActor, Data.TokenComponent, Data.bInterruptOnly) != INDEX_NONE;
}

// ---------------------------------------------------------------------------
// Lee Self Has Ability
// ---------------------------------------------------------------------------

// 내 ASC에 AbilityTag를 가진 어빌리티가 하나라도 있으면 통과
bool FLeeStateTreeCondition_SelfHasAbility::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor);
	if (!ASC || !Data.AbilityTag.IsValid())
	{
		return false;
	}
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.Ability && Spec.Ability->GetAssetTags().HasTag(Data.AbilityTag))
		{
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------
// Lee Perform Attack
// ---------------------------------------------------------------------------

// 조준 대기·종료 감지를 위해 Tick이 필요하다
FLeeStateTreeTask_PerformAttack::FLeeStateTreeTask_PerformAttack()
{
	bShouldCallTick = true;
}

// 공격 고르기 → 토큰 예약 → 후딜 기록 → (조준이 필요 없으면) 바로 어빌리티 실행
EStateTreeRunStatus FLeeStateTreeTask_PerformAttack::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.AttackIndex = INDEX_NONE;
	Data.AbilityTag = FGameplayTag();
	Data.TokenHandle = FLeeAttackClaimHandle();
	Data.ActivatedSpecHandle = FGameplayAbilitySpecHandle();
	Data.bActivated = false;
	Data.ElapsedSeconds = 0.f;

	ULeeAttackerProfileComponent* Profile = ULeeAttackerProfileComponent::FindAttackerProfileComponent(Data.Actor);
	const ULeeEnemyCombatData* CombatData = ULeeEnemyCombatData::FindForActor(Data.Actor);
	if (!Profile || !CombatData || !Data.TargetActor)
	{
		return EStateTreeRunStatus::Failed;
	}

	Data.AttackIndex = Profile->SelectAttack(*CombatData, Data.TargetActor, Data.TokenComponent, Data.bInterruptOnly);
	if (!CombatData->Attacks.IsValidIndex(Data.AttackIndex))
	{
		return EStateTreeRunStatus::Failed;
	}
	const FLeeEnemyAttackEntry& Entry = CombatData->Attacks[Data.AttackIndex];
	Data.AbilityTag = Entry.AbilityTag;

	// 토큰 예약 — 조건에서 확인했어도 그 사이 다른 적이 가져갔을 수 있으므로 여기서 실제로 잡는다
	if (Data.TokenComponent && Entry.Token.QuotaTag.IsValid())
	{
		const bool bClaimed = Entry.bPriorityToken
			? Data.TokenComponent->TryClaimPriority(Data.Actor, Entry.Token.QuotaTag, Entry.Token.Cost, Data.TokenHandle)
			: Data.TokenComponent->TryClaim(Data.Actor, Entry.Token.QuotaTag, Entry.Token.Cost, Data.TokenHandle);
		if (!bClaimed)
		{
			return EStateTreeRunStatus::Failed;
		}
	}

	// 재사용 간격 기록 + 이 공격 뒤에 쉴 시간을 남긴다 (Lee Combat Wait 후딜 모드가 꺼내 쓴다)
	Profile->RecordUse(Entry.GetReuseKey());
	Profile->SetPendingRecoverSeconds(FMath::FRandRange(Entry.RecoverMin, FMath::Max(Entry.RecoverMin, Entry.RecoverMax)));

	// 공격 어빌리티의 모션워핑이 Focus 대상을 향하므로 타깃을 Focus로 둔다
	if (Data.AIController)
	{
		Data.AIController->SetFocus(Data.TargetActor);
	}

	UE_LOG(LogLee, Log, TEXT("[EnemyAttack] %s → %s (%s)"),
		*GetNameSafe(Data.Actor), *Entry.DebugName.ToString(), *Entry.AbilityTag.ToString());

	if (Entry.bFaceTargetFirst && !IsFacing(Data.Actor, Data.TargetActor, Data.FaceToleranceDeg))
	{
		return EStateTreeRunStatus::Running; // Tick에서 조준이 끝나면 켠다
	}
	return ActivateSelectedAbility(Context, Data);
}

// 조준 대기 → 어빌리티 실행 → 어빌리티가 끝나면 성공
EStateTreeRunStatus FLeeStateTreeTask_PerformAttack::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.ElapsedSeconds += DeltaTime;

	if (!Data.bActivated)
	{
		const bool bFacing = IsFacing(Data.Actor, Data.TargetActor, Data.FaceToleranceDeg);
		if (bFacing || Data.ElapsedSeconds >= Data.FaceTimeoutSeconds)
		{
			return ActivateSelectedAbility(Context, Data);
		}
		return EStateTreeRunStatus::Running;
	}

	if (Data.EndListener && Data.EndListener->HasEnded())
	{
		return EStateTreeRunStatus::Succeeded;
	}
	if (Data.ElapsedSeconds > Data.TimeoutSeconds)
	{
		UE_LOG(LogLee, Warning, TEXT("[EnemyAttack] %s: '%s'가 %.1f초 안에 끝나지 않았습니다."),
			*GetNameSafe(Data.Actor), *Data.AbilityTag.ToString(), Data.TimeoutSeconds);
		return EStateTreeRunStatus::Failed;
	}
	return EStateTreeRunStatus::Running;
}

// 토큰은 항상 반납하고, 아직 실행 중인 어빌리티는 취소한다
void FLeeStateTreeTask_PerformAttack::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);

	const bool bEnded = Data.EndListener && Data.EndListener->HasEnded();
	if (Data.EndListener)
	{
		Data.EndListener->Unbind();
	}
	if (!bEnded && Data.ActivatedSpecHandle.IsValid())
	{
		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor))
		{
			ASC->CancelAbilityHandle(Data.ActivatedSpecHandle);
		}
	}
	Data.ActivatedSpecHandle = FGameplayAbilitySpecHandle();

	if (Data.TokenComponent && Data.TokenHandle.IsValid())
	{
		Data.TokenComponent->ReleaseByHandle(Data.TokenHandle);
	}
	Data.TokenHandle = FLeeAttackClaimHandle();

	if (Data.AIController)
	{
		Data.AIController->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

// 고른 공격의 어빌리티를 켜고 종료 감지를 건다
EStateTreeRunStatus FLeeStateTreeTask_PerformAttack::ActivateSelectedAbility(FStateTreeExecutionContext& Context, FInstanceDataType& Data) const
{
	Data.bActivated = true;
	Data.ElapsedSeconds = 0.f;

	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor);
	const FGameplayAbilitySpecHandle Handle = ULeeAttackerProfileComponent::FindAbilityHandleExact(ASC, Data.AbilityTag);
	if (!Handle.IsValid())
	{
		UE_LOG(LogLee, Warning, TEXT("[EnemyAttack] %s: 태그 '%s'를 정확히 가진 어빌리티가 1개가 아닙니다."),
			*GetNameSafe(Data.Actor), *Data.AbilityTag.ToString());
		return EStateTreeRunStatus::Failed;
	}

	if (!Data.EndListener)
	{
		Data.EndListener = NewObject<ULeeAbilityEndListener>(Context.GetOwner());
	}
	// 바로 끝나는 어빌리티도 놓치지 않도록 켜기 전에 구독한다
	Data.EndListener->Bind(ASC, Handle);
	if (!ASC->TryActivateAbility(Handle))
	{
		Data.EndListener->Unbind();
		return EStateTreeRunStatus::Failed;
	}
	Data.ActivatedSpecHandle = Handle;
	return Data.EndListener->HasEnded() ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

// ---------------------------------------------------------------------------
// Lee Combat Wait
// ---------------------------------------------------------------------------

// 시간 측정을 위해 Tick이 필요하다
FLeeStateTreeTask_CombatWait::FLeeStateTreeTask_CombatWait()
{
	bShouldCallTick = true;
}

// 대기 시간을 정하고 타깃을 바라본다
EStateTreeRunStatus FLeeStateTreeTask_CombatWait::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.ElapsedSeconds = 0.f;
	Data.StartTier = Data.DistanceTier;
	Data.DurationSeconds = FMath::FRandRange(Data.MinSeconds, FMath::Max(Data.MinSeconds, Data.MaxSeconds));

	// 후딜 모드: 직전 공격이 남긴 시간을 쓴다
	if (Data.bUseAttackRecover)
	{
		if (ULeeAttackerProfileComponent* Profile = ULeeAttackerProfileComponent::FindAttackerProfileComponent(Data.Actor))
		{
			const float RecoverSeconds = Profile->ConsumePendingRecoverSeconds();
			if (RecoverSeconds >= 0.f)
			{
				Data.DurationSeconds = RecoverSeconds;
			}
		}
	}

	if (Data.AIController && Data.TargetActor)
	{
		Data.AIController->SetFocus(Data.TargetActor);
	}
	return EStateTreeRunStatus::Running;
}

// 시간이 다 됐거나(설정 시) 거리 구간이 바뀌면 끝낸다
EStateTreeRunStatus FLeeStateTreeTask_CombatWait::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.ElapsedSeconds += DeltaTime;

	if (Data.bEndOnTierChange && Data.DistanceTier != Data.StartTier)
	{
		return EStateTreeRunStatus::Succeeded;
	}
	return (Data.ElapsedSeconds >= Data.DurationSeconds) ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

// 바라보기 해제
void FLeeStateTreeTask_CombatWait::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (Data.AIController && Data.TargetActor)
	{
		Data.AIController->ClearFocus(EAIFocusPriority::Gameplay);
	}
}
