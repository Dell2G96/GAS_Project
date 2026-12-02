// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeAttackerProfileComponent.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AAI/LeeEnemyCombatData.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"

// AttackTag의 사용 시각을 현재 월드 시각으로 갱신
void ULeeAttackerProfileComponent::RecordUse(FGameplayTag AttackTag)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !AttackTag.IsValid())
	{
		return;
	}

	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	LastUseTime.Add(AttackTag, Now);
}

// AttackTag를 마지막으로 사용한 뒤 경과한 시간(초)을 반환. 미사용 시 매우 큰 값을 반환
double ULeeAttackerProfileComponent::GetTimeSinceLastUse(FGameplayTag AttackTag) const
{
	const double* Found = LastUseTime.Find(AttackTag);
	if (!Found)
	{
		return TNumericLimits<double>::Max();
	}

	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	return Now - *Found;
}

// 26.12.02 추가 - 기록된 후딜 시간을 꺼내고 지운다
float ULeeAttackerProfileComponent::ConsumePendingRecoverSeconds()
{
	const float Seconds = PendingRecoverSeconds;
	PendingRecoverSeconds = -1.f;
	return Seconds;
}

// 26.12.02 추가 - AbilityTag를 정확히 가진 어빌리티가 딱 1개일 때만 그 핸들을 돌려준다
FGameplayAbilitySpecHandle ULeeAttackerProfileComponent::FindAbilityHandleExact(const UAbilitySystemComponent* ASC, FGameplayTag AbilityTag)
{
	if (!ASC || !AbilityTag.IsValid())
	{
		return FGameplayAbilitySpecHandle();
	}

	FGameplayAbilitySpecHandle Found;
	int32 MatchCount = 0;
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.Ability && Spec.Ability->GetAssetTags().HasTagExact(AbilityTag))
		{
			Found = Spec.Handle;
			++MatchCount;
		}
	}
	return (MatchCount == 1) ? Found : FGameplayAbilitySpecHandle();
}

// 26.12.02 추가 - 공격 1종이 지금 후보가 될 수 있는지 거른다 (가벼운 검사부터 순서대로)
bool ULeeAttackerProfileComponent::IsAttackUsable(const FLeeEnemyAttackEntry& Entry, const AActor* Target, const ULeeAttackTokenComponent* Tokens) const
{
	const AActor* Self = GetOwner();
	if (!Self || !Target || !Entry.AbilityTag.IsValid() || Entry.Weight <= 0.f)
	{
		return false;
	}

	// 거리 — 어빌리티 MaxStartDistance와 같은 기준(중심 사이 수평 거리)
	const float Distance = FVector::Dist2D(Self->GetActorLocation(), Target->GetActorLocation());
	if (Distance < Entry.MinDistance || Distance > Entry.MaxDistance)
	{
		return false;
	}

	// 각도
	if (Entry.MaxAngleDeg < 180.f)
	{
		const FVector Forward = Self->GetActorForwardVector().GetSafeNormal2D();
		const FVector ToTarget = (Target->GetActorLocation() - Self->GetActorLocation()).GetSafeNormal2D();
		if (FVector::DotProduct(Forward, ToTarget) < FMath::Cos(FMath::DegreesToRadians(Entry.MaxAngleDeg)))
		{
			return false;
		}
	}

	// 재사용 간격
	if (Entry.ReuseInterval > 0.f && GetTimeSinceLastUse(Entry.GetReuseKey()) < Entry.ReuseInterval)
	{
		return false;
	}

	UAbilitySystemComponent* SelfASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Self));
	if (!SelfASC)
	{
		return false;
	}

	// 내 상태 — 스태미나·체력·태그
	const float MaxStamina = SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetMaxStaminaAttribute());
	const float StaminaRatio = MaxStamina > 0.f ? SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()) / MaxStamina : 1.f;
	const float MaxHealth = SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetMaxHealthAttribute());
	const float HealthRatio = MaxHealth > 0.f ? SelfASC->GetNumericAttribute(ULeeSoulsStatSet::GetHealthAttribute()) / MaxHealth : 1.f;
	if (StaminaRatio < Entry.MinSelfStaminaRatio
		|| HealthRatio < Entry.MinSelfHealthRatio || HealthRatio > Entry.MaxSelfHealthRatio)
	{
		return false;
	}
	if (Entry.RequiredSelfTag.IsValid() && !SelfASC->HasMatchingGameplayTag(Entry.RequiredSelfTag))
	{
		return false;
	}

	// 타깃 태그
	if (Entry.RequiredTargetTag.IsValid())
	{
		const UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Target));
		if (!TargetASC || !TargetASC->HasMatchingGameplayTag(Entry.RequiredTargetTag))
		{
			return false;
		}
	}

	// 어빌리티 — 쿨다운·차단 태그·활성화 그룹까지 어빌리티 자신의 판정을 그대로 쓴다
	const FGameplayAbilitySpecHandle Handle = FindAbilityHandleExact(SelfASC, Entry.AbilityTag);
	const FGameplayAbilitySpec* Spec = Handle.IsValid() ? SelfASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	if (!Spec || !Spec->Ability || !Spec->Ability->CanActivateAbility(Handle, SelfASC->AbilityActorInfo.Get()))
	{
		return false;
	}

	// 토큰 — 우선 토큰은 인원 제한을 무시하므로 검사하지 않는다 (타깃에 토큰 컴포넌트가 없으면 제한 없음)
	if (Tokens && Entry.Token.QuotaTag.IsValid() && !Entry.bPriorityToken
		&& !Tokens->CanClaim(Self, Entry.Token.QuotaTag, Entry.Token.Cost))
	{
		return false;
	}

	// 26.12.03 추가 - 시야 (가장 비싼 검사라 마지막) — 직선 원거리 공격이 벽 너머로 쏘지 않게
	if (Entry.bRequireLineOfSight && !HasLineOfSightTo(Target))
	{
		return false;
	}

	return true;
}

// 26.12.03 추가 - 내 눈 높이에서 타깃 가슴까지 Visibility 트레이스가 막히지 않았는가 (나·타깃은 무시)
// 26.12.03 수정 - 다른 폰(동료 적)이 가려도 막힌 것으로 본다 → 비켜서서 쏜다.
//                 단 타깃 바로 옆(AllyNearTargetRadius 안)에 붙은 동료는 피할 수 없으니 트인 것으로 본다 (투사체가 동료를 통과함)
bool ULeeAttackerProfileComponent::HasLineOfSightTo(const AActor* Target) const
{
	const AActor* Self = GetOwner();
	if (!Self || !Target || !GetWorld())
	{
		return false;
	}

	const FVector From = Self->GetActorLocation() + FVector(0.f, 0.f, 60.f);
	const FVector To = Target->GetActorLocation() + FVector(0.f, 0.f, 40.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(LeeAttackLineOfSight), false, Self);
	Params.AddIgnoredActor(Target);

	// 타깃 바로 옆에 붙어 싸우는 폰이 가린 것은 트인 것으로 본다
	constexpr float AllyNearTargetRadius = 250.f;
	auto IsBlockingActor = [Target](const AActor* Blocker)
	{
		return !(Blocker && Blocker->IsA<APawn>()
			&& FVector::Dist2D(Blocker->GetActorLocation(), Target->GetActorLocation()) <= AllyNearTargetRadius);
	};

	// ① 벽·지형 (Visibility)
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params) && IsBlockingActor(Hit.GetActor()))
	{
		return false;
	}

	// ② 다른 폰 — Pawn 프리셋은 Visibility를 무시하는 경우가 많아 오브젝트 타입으로 따로 본다
	FHitResult PawnHit;
	if (GetWorld()->LineTraceSingleByObjectType(PawnHit, From, To, FCollisionObjectQueryParams(ECC_Pawn), Params)
		&& IsBlockingActor(PawnHit.GetActor()))
	{
		return false;
	}
	return true;
}

// 26.12.02 추가 - 후보를 거른 뒤 가중치로 1개를 뽑는다
// 26.12.02 수정 - 독점은 "내 태그 조건이 있는 공격(반격)"에만 준다. 근접 우선은 대기를 끊고 들어올 때(bInterruptOnly)만 쓰고,
//                 일반 선택에서는 다른 공격과 가중치로 경쟁한다 (근접 우선만 2.5초마다 반복되던 문제)
int32 ULeeAttackerProfileComponent::SelectAttack(const ULeeEnemyCombatData& Data, const AActor* Target, const ULeeAttackTokenComponent* Tokens, bool bInterruptOnly) const
{
	TArray<int32> Candidates;
	bool bHasExclusive = false;
	for (int32 Index = 0; Index < Data.Attacks.Num(); ++Index)
	{
		const FLeeEnemyAttackEntry& Entry = Data.Attacks[Index];
		if ((bInterruptOnly && !Entry.bInterrupts) || !IsAttackUsable(Entry, Target, Tokens))
		{
			continue;
		}
		Candidates.Add(Index);
		bHasExclusive |= Entry.IsExclusive();
	}

	// 반격처럼 지금만 쓸 수 있는 공격이 가능하면 그것만 고른다
	if (bHasExclusive)
	{
		Candidates.RemoveAll([&Data](int32 Index) { return !Data.Attacks[Index].IsExclusive(); });
	}
	if (Candidates.IsEmpty())
	{
		return INDEX_NONE;
	}

	// 가중치 = 기본 × (타깃에게 보너스 태그가 있으면 배율)
	const UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Target));
	TArray<float> Weights;
	float TotalWeight = 0.f;
	for (const int32 Index : Candidates)
	{
		const FLeeEnemyAttackEntry& Entry = Data.Attacks[Index];
		float Weight = Entry.Weight;
		if (Entry.BonusTargetTag.IsValid() && TargetASC && TargetASC->HasMatchingGameplayTag(Entry.BonusTargetTag))
		{
			Weight *= Entry.BonusWeightMultiplier;
		}
		Weights.Add(Weight);
		TotalWeight += Weight;
	}

	float Roll = FMath::FRand() * TotalWeight;
	for (int32 i = 0; i < Candidates.Num(); ++i)
	{
		Roll -= Weights[i];
		if (Roll <= 0.f)
		{
			return Candidates[i];
		}
	}
	return Candidates.Last();
}
