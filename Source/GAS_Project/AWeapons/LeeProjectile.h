// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayEffectTypes.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeGameplayAbility_Knockback.h"
#include "LeeProjectile.generated.h"

class USphereComponent;
class UProjectileMovementComponent;
class UStaticMeshComponent;

/**
 * Enemy 원거리 공격이 발사하는 단순 투사체.
 * 피해 판정은 직접 하지 않는다 — GA가 만든 GameplayEffectSpec을 그대로 들고 다니다가
 * 맞은 대상의 ASC에 ApplyGameplayEffectSpecToSelf로 넘겨, 기존 ULeeExecCalc_Damage
 * 판정 경로(가드/퍼펙트가드/회피 무적)를 근접 공격과 동일하게 통과하게 한다.
 */
UCLASS()
class GAS_PROJECT_API ALeeProjectile : public AActor
{
	GENERATED_BODY()

public:
	ALeeProjectile();

	/** GA가 발사 직전에 호출 — 데미지 Spec과 발사자를 주입한다 */
	void InitProjectile(const FGameplayEffectSpecHandle& InDamageSpec, AActor* InInstigatorActor);

	/** GA가 발사 직전에 호출 — 명중 시 넉백 값(비행 방향 기준 오프셋/시간/가드 배율)을 주입한다 */
	void InitKnockback(const FLeeKnockbackParams& InKnockback);

	/** 26.12.09 추가 - [서버] 그 자리에 멈춰 떠 있게 한다 (띄웠다가 발사 패턴). Launch 전까지 날아가지 않는다 */
	void StartHold();

	/** 26.12.09 추가 - [서버] 멈춰 있던 투사체를 Direction 방향으로 날린다 */
	void Launch(const FVector& Direction);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

	/** 26.12.09 추가 - 떠 있는 최대 시간(초). 발사 GA가 비정상 종료돼도 이 시간이 지나면 사라진다 */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Projectile|Hold", meta = (ClampMin = "0.1"))
	float HoldLifeSpan = 10.0f;

	UPROPERTY(VisibleAnywhere, Category = "Lee|Projectile")
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, Category = "Lee|Projectile")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	/** [테스트용] 2026.10.20 — 투사체를 눈으로 확인하기 위한 기본 구체 메시. 실제 무기 메시가 준비되면 교체한다 */
	UPROPERTY(VisibleAnywhere, Category = "Lee|Projectile")
	TObjectPtr<UStaticMeshComponent> VisualMesh;

	UFUNCTION()
	void OnProjectileHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		FVector NormalImpulse, const FHitResult& Hit);

	// --- 26.12.02 추가 - 퍼펙트 가드 반사 ---
	/** 퍼펙트 가드되면 사라지지 않고 방어자 쪽 투사체가 되어 쏜 적에게 되돌아간다 */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Projectile|Reflect")
	bool bReflectOnPerfectGuard = true;

	/** 반사된 투사체의 피해 = 원래 피해 × 이 값 */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Projectile|Reflect", meta = (ClampMin = "0.0"))
	float ReflectDamageScale = 0.5f;

	/** 26.12.03 수정 - 반사 비행 평균 속도(cm/s). 비행 시간 = 거리 ÷ 이 값 (0.3~1.5초로 제한) */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Projectile|Reflect", meta = (ClampMin = "100.0"))
	float ReflectFlightSpeed = 2500.0f;

	/** 26.12.03 추가 - 곡선이 패링한 쪽으로 휘는 정도(cm) */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Projectile|Reflect", meta = (ClampMin = "0.0"))
	float ReflectCurveSide = 250.0f;

	/** 26.12.03 추가 - 곡선이 위로 휘는 정도(cm) */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Projectile|Reflect", meta = (ClampMin = "0.0"))
	float ReflectCurveUp = 120.0f;

	/** 반사된 뒤 투사체가 남아 있는 시간(초) — 쏜 적이 사라졌을 때 끝없이 날지 않게 */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Projectile|Reflect", meta = (ClampMin = "0.1"))
	float ReflectLifeSpan = 4.0f;

	/** 26.12.03 추가 - 반사 중에만 켜지는 틱: 곡선을 따라 쏜 적에게 이동한다 */
	virtual void Tick(float DeltaSeconds) override;

private:
	/** 26.12.02 추가 - [서버] 퍼펙트 가드 반사 시작: 데미지 출처를 방어자로 바꾸고 곡선 비행을 시작한다 */
	void StartReflect(AActor* Defender, UAbilitySystemComponent* DefenderASC, float SideSign);

	/** 26.12.03 추가 - 반사 곡선의 도착점 (쏜 적의 현재 위치, 매 틱 다시 읽어 움직여도 따라간다) */
	FVector GetReflectTargetLocation() const;

	/** 26.12.03 추가 - [서버] 같은 편에 닿으면 그 액터를 무시하고 같은 속도로 계속 날아간다 */
	void PassThroughAlly(AActor* Ally);

	FGameplayEffectSpecHandle DamageSpec;

	FLeeKnockbackParams Knockback;

	UPROPERTY()
	TObjectPtr<AActor> InstigatorActorRef;

	/** 26.12.02 추가 - 이미 한 번 반사됐는가 (반사된 투사체는 다시 반사하지 않는다) */
	bool bReflected = false;

	/** 26.12.09 추가 - 떠 있는 중인가. 클라이언트도 같은 상태(멈춤/비행)를 맞추도록 리플리케이트한다 */
	UPROPERTY(ReplicatedUsing = OnRep_Holding)
	bool bHolding = false;

	/** 26.12.09 추가 - Launch 방향. bHolding과 함께 리플리케이트되어 클라이언트가 같은 방향으로 날린다 */
	UPROPERTY(Replicated)
	FVector_NetQuantizeNormal LaunchDirection = FVector::ForwardVector;

	UFUNCTION()
	void OnRep_Holding();

	/** 26.12.09 추가 - bHolding에 맞춰 이동을 멈추거나 LaunchDirection으로 날린다 (서버·클라이언트 공용) */
	void ApplyHoldState();

	/** 26.12.03 수정 - 반사 곡선: 돌아갈 대상, 시작점, 휘는 쪽(옆 방향 벡터), 경과·총 비행 시간 */
	TWeakObjectPtr<AActor> ReflectTarget;
	FVector ReflectStart = FVector::ZeroVector;
	FVector ReflectSideDir = FVector::ZeroVector;
	float ReflectElapsed = 0.0f;
	float ReflectDuration = 1.0f;
};
