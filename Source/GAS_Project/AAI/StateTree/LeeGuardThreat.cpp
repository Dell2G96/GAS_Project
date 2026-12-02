// 26.11.08 신규 - Enemy 공용 반응 가드: 플레이어 근접 공격의 타격 시점 감지

#include "LeeGuardThreat.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Character.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeGameplayAbility_AttackMelee.h"
#include "GAS_Project/Notifies/ANS_WeaponTrace.h"

// 이번 공격 기억을 지운다 (연속 공격 기억 MissCount·LastThreatTime은 남긴다)
void FLeeGuardThreatState::Reset()
{
	Montage = nullptr;
	LastPosition = 0.f;
	RolledNotifyIndex = INDEX_NONE;
	bGuardRolled = false;
	bPerfectRolled = false;
	bRefreshIssued = false;
	bDodgeRolled = false;
	bPerfectDodgeRolled = false;
}

namespace
{
	/** 반응하지 못한 구간 수의 상한 (계수 거듭제곱이 끝없이 커지지 않게) */
	constexpr int32 MaxMissCount = 20;

	// 26.12.01 추가 - 지금 반응 확률 = 기본(가드+회피) × 계수^MissCount, 상한 MaxReactChance
	float CalcReactChance(const FLeeGuardThreatState& State, const FLeeReactionSettings& Settings)
	{
		const float BaseChance = FMath::Clamp(Settings.GuardChance + Settings.DodgeChance, 0.f, 1.f);
		const float Multiplier = FMath::Max(Settings.MissChanceMultiplier, 1.f);
		const float Scaled = BaseChance * FMath::Pow(Multiplier, static_cast<float>(State.MissCount));
		// 상한을 기본 확률보다 작게 넣어도 기본 확률은 유지한다
		const float Cap = FMath::Clamp(FMath::Max(Settings.MaxReactChance, BaseChance), 0.f, 1.f);
		return FMath::Min(Scaled, Cap);
	}

	// 26.12.01 추가 - 새 판정 구간 1회 추첨: 반응 여부 → 가드/회피(고정 비율) → 퍼펙트 여부
	void RollReaction(FLeeGuardThreatState& State, const FLeeReactionSettings& Settings, float ReactChance, bool bCountMiss)
	{
		State.bGuardRolled = false;
		State.bPerfectRolled = false;
		State.bDodgeRolled = false;
		State.bPerfectDodgeRolled = false;

		if (FMath::FRand() >= ReactChance)
		{
			// 반응 못함 → 다음 구간 확률이 오른다 (근접 거리에서 본 공격만 센다)
			if (bCountMiss)
			{
				State.MissCount = FMath::Min(State.MissCount + 1, MaxMissCount);
			}
			return;
		}

		// 반응함 → 상승한 확률을 처음으로
		State.MissCount = 0;

		// 가드:회피 = GuardChance:DodgeChance
		const float Total = Settings.GuardChance + Settings.DodgeChance;
		if (FMath::FRand() * Total < Settings.GuardChance)
		{
			State.bGuardRolled = true;
			State.bPerfectRolled = FMath::FRand() < Settings.PerfectGuardChance;
		}
		else
		{
			State.bDodgeRolled = true;
			State.bPerfectDodgeRolled = FMath::FRand() < Settings.PerfectDodgeChance;
		}
	}

	// 타깃이 근접 공격 어빌리티로 재생 중인 몽타주와 AnimInstance를 찾는다 (없으면 false)
	bool FindAttackMontage(const AActor* Target, UAnimMontage*& OutMontage, UAnimInstance*& OutAnimInstance)
	{
		const ACharacter* Character = Cast<ACharacter>(Target);
		if (!Character || !Character->IsPlayerControlled() || !Character->GetMesh())
		{
			return false;
		}

		const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Target));
		const UGameplayAbility* Animating = ASC ? ASC->GetAnimatingAbility() : nullptr;
		if (!Animating || !Animating->IsA<ULeeGameplayAbility_AttackMelee>())
		{
			return false;
		}

		OutMontage = ASC->GetCurrentMontage();
		OutAnimInstance = Character->GetMesh()->GetAnimInstance();
		return OutMontage && OutAnimInstance && OutAnimInstance->Montage_IsPlaying(OutMontage);
	}
}

// 판정 구간 탐색 → 구간마다 반응 확률 추첨 → 지금 가드/퍼펙트 갱신/회피 여부 계산
FLeeGuardThreatResult LeeGuardThreat::Update(FLeeGuardThreatState& State, const AActor* Target,
	const FLeeReactionSettings& Settings, double Now, bool bCountMiss, bool bCanReact, bool bInHitReact)
{
	FLeeGuardThreatResult Result;

	// 26.12.02 추가 - 경직이 풀리면 경직 탈출 타수를 처음부터 다시 센다
	if (!bInHitReact)
	{
		State.HitReactHitCount = 0;
	}

	UAnimMontage* Montage = nullptr;
	UAnimInstance* AnimInstance = nullptr;
	if (!FindAttackMontage(Target, Montage, AnimInstance))
	{
		State.Reset();
		return Result;
	}

	// 26.12.01 추가 - 플레이어 공격이 MissResetTime 동안 끊겼다면 상승한 반응 확률을 처음으로 되돌린다
	if (State.LastThreatTime >= 0.0 && Now - State.LastThreatTime > Settings.MissResetTime)
	{
		State.MissCount = 0;
	}
	State.LastThreatTime = Now;

	const float Position = AnimInstance->Montage_GetPosition(Montage);

	// 다른 몽타주로 바뀌었거나 같은 몽타주를 처음부터 다시 재생하면 새 공격으로 본다
	if (State.Montage.Get() != Montage || Position < State.LastPosition)
	{
		State.Reset();
		State.Montage = Montage;
	}
	State.LastPosition = Position;

	// 현재 구간: 진행 중인 판정 구간, 없으면 가장 가까운 다음 판정 구간
	int32 CurrentIndex = INDEX_NONE;
	float CurrentStart = 0.f;
	for (int32 Index = 0; Index < Montage->Notifies.Num(); ++Index)
	{
		const FAnimNotifyEvent& Notify = Montage->Notifies[Index];
		if (!Notify.NotifyStateClass || !Notify.NotifyStateClass->IsA<UANS_WeaponTrace>())
		{
			continue;
		}

		const float Start = Notify.GetTriggerTime();
		const float End = Start + Notify.GetDuration();
		if (Position >= Start && Position <= End)
		{
			CurrentIndex = Index;
			CurrentStart = Position; // 이미 판정 중 → 남은 시간 0
			break;
		}
		if (Start > Position && (CurrentIndex == INDEX_NONE || Start < CurrentStart))
		{
			CurrentIndex = Index;
			CurrentStart = Start;
		}
	}

	if (CurrentIndex == INDEX_NONE)
	{
		return Result;
	}

	const float PlayRate = FMath::Max(KINDA_SMALL_NUMBER, AnimInstance->Montage_GetPlayRate(Montage) * Montage->RateScale);
	const float TimeToHit = (CurrentStart - Position) / PlayRate;

	// 새 구간을 처음 봤을 때만 확률을 굴린다
	Result.ReactChance = CalcReactChance(State, Settings);
	if (State.RolledNotifyIndex != CurrentIndex)
	{
		State.RolledNotifyIndex = CurrentIndex;
		State.bRefreshIssued = false;

		// 26.12.02 추가 - 경직 탈출: 경직 중이면 탈출 타수(경직 시작 때 무작위로 정함)에 도달한 뒤부터만 추첨한다
		bool bCanRollNow = bCanReact && !bInHitReact;
		if (bCanReact && bInHitReact && Settings.HitReactEscapeMaxHits > 0)
		{
			if (State.HitReactHitCount == 0)
			{
				const int32 MinHits = FMath::Max(1, Settings.HitReactEscapeMinHits);
				State.EscapeHitsNeeded = FMath::RandRange(MinHits, FMath::Max(MinHits, Settings.HitReactEscapeMaxHits));
			}
			++State.HitReactHitCount;
			bCanRollNow = State.HitReactHitCount >= State.EscapeHitsNeeded;
		}

		if (bCanRollNow)
		{
			RollReaction(State, Settings, Result.ReactChance, bCountMiss);
			Result.bRolledThisTick = true;

			// 경직 중 가드·회피가 뽑혔으면 탈출 — 다음 경직은 타수를 새로 정한다
			if (bInHitReact && (State.bGuardRolled || State.bDodgeRolled))
			{
				Result.bEscapedHitReact = true;
				State.HitReactHitCount = 0;
			}
		}
		else
		{
			// 26.12.02 추가 - 경직·그로기·공격 중이면 반응해도 실행되지 않으므로 굴리지 않고, 이 타격을 "반응 못함"으로만 센다
			State.bGuardRolled = false;
			State.bPerfectRolled = false;
			State.bDodgeRolled = false;
			State.bPerfectDodgeRolled = false;
			if (bCountMiss)
			{
				State.MissCount = FMath::Min(State.MissCount + 1, MaxMissCount);
			}
			Result.bSkippedThisTick = true;
		}
	}

	const bool bInLeadTime = TimeToHit <= Settings.PerfectGuardLeadTime;

	// 26.12.01 추가 - 회피는 리드 타임에 도달한 순간 시작한다.
	// 일반 회피는 무적 구간 안·퍼펙트 구간 밖에, 퍼펙트 회피는 퍼펙트 구간 안에 타격이 들어오도록 시작 시점을 다르게 둔다
	if (State.bDodgeRolled)
	{
		const float DodgeLeadTime = State.bPerfectDodgeRolled ? Settings.PerfectDodgeLeadTime : Settings.DodgeLeadTime;
		Result.bShouldDodgeNow = TimeToHit <= DodgeLeadTime;
	}

	Result.bThreatActive = true;
	// 26.11.25 수정 - 가드는 일반·퍼펙트 모두 공격을 보자마자 올린다.
	// 이전에는 퍼펙트를 노릴 때 타격 직전까지 가드를 미뤘는데, 그 사이 "근접 즉시 공격" 전환이 먼저 통과해 퍼펙트 기회가 사라졌다.
	// 퍼펙트는 타격 직전에 bShouldRefreshPerfect로 GA_Guard의 퍼펙트 판정 시간을 다시 열어 만든다.
	Result.bShouldGuardNow = State.bGuardRolled;
	Result.bShouldRefreshPerfect = State.bPerfectRolled && !State.bRefreshIssued && bInLeadTime;
	if (Result.bShouldRefreshPerfect)
	{
		State.bRefreshIssued = true;
	}
	return Result;
}
