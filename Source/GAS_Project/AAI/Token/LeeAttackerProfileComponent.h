// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "GAS_Project/AAI/Token/LeeAttackTokenComponent.h"
#include "LeeAttackerProfileComponent.generated.h"

class ULeeEnemyCombatData;
struct FLeeEnemyAttackEntry;

/**
 * Enemy Pawn에 부착하는 공격 프로필 컴포넌트.
 * 각 공격 종류(약공격/강공격/원거리)의 Quota 태그·Cost를 노출하고,
 * Utility AI의 "마지막 사용 후 경과 시간" 계산에 쓰일 사용 시각을 기록한다.
 * (Q8 결정안: 강공격에 GAS Cooldown GE가 없으므로, 실제 게임플레이 제한과 무관한
 *  순수 AI 행동 편향 값으로 이 컴포넌트가 직접 TMap에 기록·조회한다.)
 */
UCLASS(Blueprintable, ClassGroup = (Lee), meta = (BlueprintSpawnableComponent))
class GAS_PROJECT_API ULeeAttackerProfileComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Lee|AttackToken")
	static ULeeAttackerProfileComponent* FindAttackerProfileComponent(const AActor* Actor)
	{
		return Actor ? Actor->FindComponentByClass<ULeeAttackerProfileComponent>() : nullptr;
	}

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|AttackToken")
	FLeeAttackReservationConfig LightAttack;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|AttackToken")
	FLeeAttackReservationConfig HeavyAttack;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|AttackToken")
	FLeeAttackReservationConfig RangedAttack;

	/** 원거리 공격 아키타입 여부 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|AttackToken")
	bool bCanRangedAttack = false;

	/** [서버] AttackTag의 사용 시각을 현재 시각으로 기록 (Claim 성공 시 호출) */
	UFUNCTION(BlueprintCallable, Category = "Lee|AttackToken")
	void RecordUse(FGameplayTag AttackTag);

	/** [서버] AttackTag의 마지막 사용 후 경과 시간(초). 한 번도 사용하지 않았으면 매우 큰 값을 반환 */
	UFUNCTION(BlueprintPure, Category = "Lee|AttackToken")
	double GetTimeSinceLastUse(FGameplayTag AttackTag) const;

	/**
	 * 26.12.02 추가 - [서버] 전투 데이터의 공격 목록에서 지금 쓸 공격 1개를 고른다.
	 * 거리·각도·스태미나·체력·태그·재사용 간격·어빌리티 활성화 가능·토큰 가능으로 거른 뒤 가중치로 뽑는다.
	 * 반격(끼어들기 + 내 태그 조건)이 후보에 있으면 그것만 고른다. bInterruptOnly면 끼어드는 공격만 본다.
	 * @return 고른 공격의 Attacks 배열 번호, 없으면 INDEX_NONE
	 */
	int32 SelectAttack(const ULeeEnemyCombatData& Data, const AActor* Target, const ULeeAttackTokenComponent* Tokens, bool bInterruptOnly) const;

	/** 26.12.02 추가 - [서버] 다음 후딜 시간 (공격 수행 태스크가 기록, 후딜 대기 태스크가 꺼내 쓴다). 음수면 기록 없음 */
	void SetPendingRecoverSeconds(float Seconds) { PendingRecoverSeconds = Seconds; }

	/** 26.12.02 추가 - [서버] 기록된 후딜 시간을 꺼내고 지운다 (없으면 음수) */
	float ConsumePendingRecoverSeconds();

	/** 26.12.02 추가 - ASC에서 AbilityTag를 정확히 가진 어빌리티 스펙 1개의 핸들 (0개·2개 이상이면 무효 핸들) */
	static FGameplayAbilitySpecHandle FindAbilityHandleExact(const class UAbilitySystemComponent* ASC, FGameplayTag AbilityTag);

private:
	/** 공격 1종이 지금 후보가 될 수 있는지 (가중치 계산 전 거르기) */
	bool IsAttackUsable(const FLeeEnemyAttackEntry& Entry, const AActor* Target, const ULeeAttackTokenComponent* Tokens) const;

	/** 26.12.03 추가 - 내 눈에서 타깃까지 시야가 트였는가 (bRequireLineOfSight 공격용) */
	bool HasLineOfSightTo(const AActor* Target) const;

	/** [서버 전용] 마지막 공격의 후딜 시간 */
	float PendingRecoverSeconds = -1.f;

	/** [서버 전용] 공격 태그별 마지막 사용 시각 */
	TMap<FGameplayTag, double> LastUseTime;
};
