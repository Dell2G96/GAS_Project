// 26.12.01 신규 - Enemy 전용 회피 어빌리티 (StateTree HitReact/Dodge 상태가 실행)

#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility.h"
#include "ActiveGameplayEffectHandle.h"
#include "LeeGameplayAbility_EnemyDodge.generated.h"

class UAnimMontage;
class UGameplayEffect;

/**
 * Enemy 회피 — 입력 없이 AI가 켠다. 타깃을 바라본 뒤 DodgeMontages 중 하나를 무작위로 재생한다.
 * 무적·퍼펙트 회피 판정은 플레이어 회피와 같은 GE(GE_DodgeInvincible, GE_PerfectDodgeWindow)를 쓰고,
 * 퍼펙트 회피에 성공하면 반격 윈도우 GE를 걸어 StateTree Counter 상태가 반격하게 한다.
 */
UCLASS()
class GAS_PROJECT_API ULeeGameplayAbility_EnemyDodge : public ULeeGameplayAbility
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_EnemyDodge(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool CanActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags,
		const FGameplayTagContainer* TargetTags,
		FGameplayTagContainer* OptionalRelevantTags) const override;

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
	/** 회피 몽타주 목록 — 하나를 무작위로 재생한다 (예: 뒤·왼쪽·오른쪽 스텝). 비어 있으면 활성화되지 않는다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge")
	TArray<TObjectPtr<UAnimMontage>> DodgeMontages;

	/** 몽타주 시작 후 무적이 시작되는 시간 (초) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge", meta = (ClampMin = "0.0"))
	float IFrameStartTime = 0.05f;

	/** 몽타주 시작 후 무적이 끝나는 시간 (초) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge", meta = (ClampMin = "0.0"))
	float IFrameEndTime = 0.45f;

	/** 무적 시작부터 퍼펙트 회피로 인정하는 시간 (초) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge", meta = (ClampMin = "0.0"))
	float PerfectDodgeWindow = 0.15f;

	/** 퍼펙트 회피 성공 시 반격 윈도우 지속시간 (초) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge", meta = (ClampMin = "0.0"))
	float CounterWindowDuration = 1.0f;

	/** 무적 GE (GE_DodgeInvincible) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge|Effect")
	TSubclassOf<UGameplayEffect> InvincibleEffect;

	/** 퍼펙트 회피 윈도우 GE (GE_PerfectDodgeWindow, Duration = SetByCaller Souls.SetByCaller.Duration) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge|Effect")
	TSubclassOf<UGameplayEffect> PerfectDodgeWindowEffect;

	/** 반격 윈도우 GE (Status.CounterWindow 부여, Duration = SetByCaller Souls.SetByCaller.Duration) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge|Effect")
	TSubclassOf<UGameplayEffect> CounterWindowEffect;

	/**
	 * 26.12.02 추가 - 퍼펙트 회피 성공 시 이번 회피에 쓴 스태미나를 돌려줄 GE (플레이어 회피와 같은 방식).
	 * Instant, Stamina AddBase, SetByCaller(Souls.SetByCaller.StaminaDamage) → BP에서 GE_StaminaDamage 지정. 비우면 환급 없음
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|EnemyDodge|Effect")
	TSubclassOf<UGameplayEffect> StaminaRefundEffect;

private:
	/** [서버] 무적 시작 — 무적 GE + 퍼펙트 회피 윈도우 GE */
	void OnIFrameBegin();

	/** [서버] 무적 종료 — 무적 GE 제거 */
	void OnIFrameEnd();

	/** 퍼펙트 회피 성공 — 반격 윈도우 + 잔상 Cue */
	UFUNCTION()
	void OnPerfectDodgeEventReceived(FGameplayEventData Payload);

	UFUNCTION()
	void OnMontageCompleted();

	UFUNCTION()
	void OnMontageInterrupted();

	/** 현재 타깃(ULeeTargetSelectionComponent)을 바라보게 돌린다 — 옆·뒤 스텝 방향이 공격자 기준이 되도록 */
	void FaceCurrentTarget() const;

	/** 무적/퍼펙트 윈도우 GE와 타이머 정리 — 모든 종료 경로가 거친다 */
	void CleanupDefenseWindows();

	/** SetByCaller Duration 방식 GE 적용 */
	FActiveGameplayEffectHandle ApplyDurationEffect(TSubclassOf<UGameplayEffect> EffectClass, float Duration);

	/** 26.12.02 추가 - [서버] 이번 회피 비용으로 실제 줄어든 스태미나를 퍼펙트 회피 시 돌려준다 */
	void RefundDodgeStamina();

	/** 26.12.02 추가 - 이번 회피에 쓴 스태미나 / 이미 환급했는가 (한 회피에 한 번만) */
	float DodgeStaminaSpent = 0.f;
	bool bStaminaRefunded = false;

	FActiveGameplayEffectHandle InvincibleHandle;
	FActiveGameplayEffectHandle PerfectDodgeWindowHandle;
	FTimerHandle IFrameBeginTimerHandle;
	FTimerHandle IFrameEndTimerHandle;
};
