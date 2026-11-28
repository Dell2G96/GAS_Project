// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility.h"
#include "LeeGameplayAbility_Airborne.generated.h"

class UAnimMontage;

/**
 * 26.11.29 추가 - 띄우기(Air Combo) 피해자 어빌리티 (서버 전용, Souls.Events.Combat.Launch 이벤트로 활성화).
 * 위로 띄움 → (공중에서 맞으면 살짝 다시 띄움) → 착지해 누움 → 일어나기 몽타주 → 종료.
 * 뜬 순간부터 기상 끝까지 Status.Airborne, 착지 후에는 Status.Airborne.Down을 붙인다 (ABP·피격 분기·데미지 배율이 읽음).
 */
UCLASS()
class GAS_PROJECT_API ULeeGameplayAbility_Airborne : public ULeeGameplayAbility
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_Airborne(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** 처음 띄우는 높이(cm) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Airborne", meta = (ClampMin = "0.0"))
	float LaunchHeight = 250.0f;

	/** 처음 띄울 때 공격자 반대쪽으로 밀리는 속도(cm/s). 0이면 제자리에서 수직으로 뜬다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Airborne", meta = (ClampMin = "0.0"))
	float LaunchBackSpeed = 200.0f;

	/** 공중에서 맞을 때마다 다시 띄우는 높이(cm). 맞는 순간 수평 이동은 멈춘다 (공격자 앞에 머물도록) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Airborne", meta = (ClampMin = "0.0"))
	float AirHitHeight = 60.0f;

	/** 착지 후 누워 있는 시간(초). 이 시간이 지나면 일어나기 몽타주를 재생한다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Airborne", meta = (ClampMin = "0.0"))
	float DownDuration = 1.5f;

	/** 일어나기 몽타주 (Slot 'Full'). 비어 있으면 누운 시간이 끝나는 즉시 종료한다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Airborne")
	TObjectPtr<UAnimMontage> GetUpMontage;

	/** 안전장치 — 이 시간(초) 안에 착지하지 못하면 착지한 것으로 처리한다 (턱에 걸림 등) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Airborne", meta = (ClampMin = "0.5"))
	float MaxAirTime = 3.0f;

private:
	/** 높이(cm)만큼 오르는 데 필요한 위쪽 속도 = √(2·중력·높이) */
	float GetLaunchSpeedForHeight(float Height) const;

	/** 공중에서 맞음 — 살짝 다시 띄운다 (착지 후에는 무시) */
	UFUNCTION()
	void OnAirHitEvent(FGameplayEventData Payload);

	/** 착지 — 스태미나가 0이면 누운 그로기로, 아니면 누운 자세 유지 후 기상 예약 */
	UFUNCTION()
	void OnLanded(const FHitResult& Hit);

	/** MaxAirTime 안전장치 타이머 콜백 */
	void OnMaxAirTimeReached();

	/** 누운 시간이 끝남 — 일어나기 몽타주 재생 (없으면 바로 종료) */
	void StartGetUp();

	/** 일어나기 몽타주 끝(블렌드 아웃 시작 포함) — 어빌리티 종료 */
	UFUNCTION()
	void OnGetUpFinished();

	/** 상태 태그를 서버 태그 + 복제 태그로 함께 붙이거나 뗀다 (게스트 ABP가 볼 수 있도록) */
	void SetStatusTag(const FGameplayTag& Tag, bool bAdd);

	/** 26.11.29 추가 - 지금 스태미나가 0 이하인지 */
	bool IsStaminaEmpty() const;

	/** 26.11.29 추가 - 띄운 순간이나 공중에서 맞은 순간 스태미나가 0이었는지 (공중에서 조금 회복돼도 착지 그로기를 유지) */
	bool bStaminaEmptyWhileAirborne = false;

	/** 띄운 공격자 (착지 순간 그로기 진입 시 Instigator로 넘긴다) */
	TWeakObjectPtr<AActor> LaunchInstigator;

	bool bLanded = false;
	bool bAddedAirborneTag = false;
	bool bAddedDownTag = false;

	FTimerHandle MaxAirTimeHandle;
	FTimerHandle DownTimerHandle;
};
