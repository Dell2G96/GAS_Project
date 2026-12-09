// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility.h"
#include "LeeGameplayAbility_Knockback.h"
#include "LeeGameplayAbility_EnemyRangedAttack.generated.h"

class UAnimMontage;
class UGameplayEffect;
class ALeeProjectile;

/**
 * 26.12.09 추가 - Fire 이벤트를 받았을 때 투사체를 어떻게 쏘는가.
 * 연사는 따로 두지 않는다 — 단발 + 몽타주에 Fire 노티파이를 여러 개 찍으면 된다
 */
UENUM(BlueprintType)
enum class ELeeRangedFirePattern : uint8
{
	Single			UMETA(DisplayName = "단발 (Fire마다 1발, 연사는 Fire 여러 개)"),
	Fan				UMETA(DisplayName = "부채꼴 (Fire 한 번에 여러 발 동시)"),
	HoverThenFire	UMETA(DisplayName = "띄웠다가 발사 (첫 Fire 띄움, 다음 Fire마다 1발)")
};

/**
 * 원거리 공격 1개 엔트리 — 몽타주 + 투사체 + 데미지 + 공격 속성 태그.
 * FLeeMeleeAttackData와 짝을 맞춘 구조체 (근접은 트레이스, 원거리는 투사체 스폰).
 */
USTRUCT(BlueprintType)
struct FLeeRangedAttackData
{
	GENERATED_BODY()

	/** 재생할 시전 몽타주 (Fire 노티파이 포함) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UAnimMontage> Montage = nullptr;

	/** 발사할 투사체 클래스 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TSubclassOf<ALeeProjectile> ProjectileClass;

	/** 명중 시 데미지. SetByCaller로 GE에 전달 (음수 변환은 적용 시점에 처리) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0.0"))
	float BaseDamage = 20.0f;

	/** 데미지 GE Spec에 DynamicAssetTag로 실리는 속성 태그. Souls.DamageType.Attack.Projectile은 자동으로 추가된다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGameplayTagContainer DamageTypeTags;

	/** 발사 원점 소켓 이름. 메시에 없으면 액터 위치를 그대로 쓴다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName MuzzleSocketName = TEXT("Muzzle");

	/** [넉백] 명중 시 넉백 (투사체 비행 방향 기준 X=앞, Y=오른쪽, Z=위). 퍼펙트 가드는 넉백 없음 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|Ranged|Knockback")
	FLeeKnockbackParams Knockback;

	// --- 26.12.09 추가 - 다중 투사체 ---

	/** Fire 이벤트 한 번에 쏘는 방식 (기본: 단발) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|Ranged|Pattern")
	ELeeRangedFirePattern FirePattern = ELeeRangedFirePattern::Single;

	/** 쏘는 발 수 (부채꼴: 동시에 쏘는 수, 띄웠다가 발사: 띄우는 수) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|Ranged|Pattern", meta = (ClampMin = "1", EditCondition = "FirePattern != ELeeRangedFirePattern::Single", EditConditionHides))
	int32 ProjectileCount = 5;

	/** [부채꼴] 양 끝 투사체 사이 각도(도). 가운데가 대상을 향한다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|Ranged|Pattern", meta = (ClampMin = "0.0", ClampMax = "180.0", EditCondition = "FirePattern == ELeeRangedFirePattern::Fan", EditConditionHides))
	float SpreadAngle = 60.0f;

	/** [띄웠다가 발사] 몽타주가 끝났는데 아직 날리지 않은 투사체가 있으면, 이 간격(초)으로 하나씩 마저 날린다 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|Ranged|Pattern", meta = (ClampMin = "0.01", EditCondition = "FirePattern == ELeeRangedFirePattern::HoverThenFire", EditConditionHides))
	float HoverFallbackInterval = 0.2f;

	/** [띄웠다가 발사] 띄우는 반원의 반지름(cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|Ranged|Pattern", meta = (ClampMin = "0.0", EditCondition = "FirePattern == ELeeRangedFirePattern::HoverThenFire", EditConditionHides))
	float HoverRadius = 80.0f;

	/** [띄웠다가 발사] 반원 중심의 높이 — 캐릭터 중심(캡슐 중심)에서 위로(cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lee|Ranged|Pattern", meta = (EditCondition = "FirePattern == ELeeRangedFirePattern::HoverThenFire", EditConditionHides))
	float HoverHeight = 60.0f;
};

/**
 * Enemy 원거리 공격 어빌리티.
 *
 * 기본 흐름:
 *  1) ActivateAbility -> 공격 데이터 검증 -> CommitAbility (비용/쿨다운은 BP에서 지정하지 않으면 무동작 —
 *     발사 빈도는 AttackTokenComponent/StateTree의 TimeSinceLastUse가 전담한다)
 *  2) ActivationOwnedTags에 의해 Souls.Status.Attack.Attacking 태그 자동 부여
 *     (Lee Activate Ability StateTree Task가 이 태그로 종료를 판정하는 fallback 경로이므로 필수)
 *  3) WaitGameplayEvent(FireEventTag) 등록 (다연발 몽타주 지원을 위해 반복 수신) -> PlayMontageAndWait
 *  4) Fire 이벤트 수신마다 그 시점 타겟 위치로 투사체 1개 발사 (발사 순간 현재 위치 조준, 선행 없음)
 *  5) 몽타주 완료/중단 -> EndAbility -> Attacking 태그 자동 제거
 *
 * AttackMelee와의 차이: 근접은 Trace 이벤트로 즉시 HitResult에 데미지를 적용하지만,
 * 원거리는 투사체를 날려 보내고 실제 피해 판정은 ALeeProjectile::OnProjectileHit에서 일어난다.
 * 두 경로 모두 최종적으로 같은 ULeeExecCalc_Damage를 거치므로 가드/퍼펙트가드/회피 무적 규칙이 동일하다.
 */
UCLASS()
class GAS_PROJECT_API ULeeGameplayAbility_EnemyRangedAttack : public ULeeGameplayAbility
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_EnemyRangedAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled) override;

protected:
	/** 공격 데이터 풀. 1개 이상 등록. 활성화 시 랜덤 선택. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Ranged|Montage")
	TArray<FLeeRangedAttackData> AttackDataList;

	/** 명중 시 적용할 데미지 GE. ULeeExecCalc_Damage 기반 Execution을 가진 GE를 지정해야 가드/무적 규칙이 적용된다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Ranged|Damage")
	TSubclassOf<UGameplayEffect> DamageEffect;

	/** 몽타주 Fire 노티파이(Lee Gameplay Event (Server))가 발사하는 이벤트 태그 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Ranged|Event")
	FGameplayTag FireEventTag;

	/** [모션워핑] 시전 중 회전 정렬용 워프 타깃 이름 (AttackMelee와 동일 규약) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Ranged|Warp")
	FName WarpTargetName = TEXT("AttackWarp");

	/** 현재 활성화된 공격의 데이터 (활성화 시 확정, 종료 시 초기화) */
	UPROPERTY(Transient)
	FLeeRangedAttackData CurrentAttackData;

	/** 조준 기준 대상 — 기본(Enemy)은 AIController의 네이티브 Focus(AttackMelee와 동일 규약) */
	virtual AActor* GetAimTarget() const;

	/** 회전 전용 워프 타깃을 GetAimTarget() 기준으로 갱신한다 */
	void UpdateFacingWarpTarget();

	UFUNCTION()
	virtual void OnMontageCompleted();

	UFUNCTION()
	virtual void OnMontageInterrupted();

	/** Fire 이벤트 수신 — 26.12.09 수정: 공격 데이터의 FirePattern대로 쏜다 (단발·부채꼴·띄웠다가 발사) */
	UFUNCTION()
	void OnFireEventReceived(FGameplayEventData Payload);

	/** 26.12.09 추가 - Fire 한 번을 FirePattern에 맞춰 처리한다 (Fire 이벤트·몽타주 없는 즉시 발사 공용) */
	void HandleFire();

	/** 26.12.09 추가 - 발사 원점 (머즐 소켓, 없으면 액터 위치) */
	FVector GetMuzzleLocation() const;

	/** 26.12.09 추가 - 데미지 Spec을 만들어 Location·Rotation에 투사체 1개를 스폰한다. 실패하면 nullptr */
	ALeeProjectile* SpawnProjectile(const FVector& Location, const FRotator& Rotation);

	/** 26.12.09 추가 - [부채꼴] 대상 방향을 가운데로 SpreadAngle 안에 ProjectileCount발을 동시에 쏜다 */
	void FireFan();

	/** 26.12.09 추가 - [띄웠다가 발사] 어깨 뒤 반원에 ProjectileCount발을 띄운다 */
	void SpawnHoverProjectiles();

	/** 26.12.09 추가 - [띄웠다가 발사] 떠 있는 투사체 하나를 그 순간 대상 위치로 날린다 (Fire 이벤트·남은 것 마저 날리기 공용) */
	void LaunchNextHoverProjectile();

	/** 26.12.09 추가 - [띄웠다가 발사] 몽타주가 끝난 뒤 남은 투사체를 간격 두고 날리는 타이머 한 번. 다 날리면 어빌리티를 끝낸다 */
	void LaunchRemainingHoverTick();

	/** 26.12.09 추가 - 남은 투사체 타이머를 멈추고, 아직 날리지 않은 투사체를 없앤다 */
	void StopFirePattern();

	/** 26.12.09 추가 - [띄웠다가 발사] 몽타주가 끝난 뒤 남은 것을 날리는 타이머 */
	FTimerHandle HoverFallbackTimerHandle;

	/** 26.12.09 추가 - [띄웠다가 발사] 이번 공격에서 이미 띄웠는가 (다 날린 뒤 Fire가 더 와도 다시 띄우지 않는다) */
	bool bHoverSpawned = false;

	/** 26.12.09 추가 - [띄웠다가 발사] 아직 날리지 않은 투사체 (앞에서부터 날린다) */
	UPROPERTY(Transient)
	TArray<TObjectPtr<ALeeProjectile>> HoveringProjectiles;

	/**
	 * 실제 발사 처리 — 그 시점 대상 위치로 투사체 1발 (단발·연사가 사용).
	 * 26.12.09 수정 - 스폰·데미지 Spec 생성은 SpawnProjectile로 분리했다.
	 * [임시/테스트용] 2026.10.19 — 프로젝트에 Morgana용 캐스팅 몽타주가 아직 없어서,
	 * AttackDataList의 Montage가 비어있으면 애니메이션 없이 즉시 발사하도록 허용했다.
	 * 몽타주가 준비되면 이 분기는 제거하고 항상 Fire 이벤트를 거치도록 되돌려야 한다.
	 */
	void FireOnce();
};
