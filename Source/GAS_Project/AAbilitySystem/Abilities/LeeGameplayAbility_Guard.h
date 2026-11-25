// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility.h"
#include "ActiveGameplayEffectHandle.h"
#include "LeeGameplayAbility_Guard.generated.h"

class UAnimMontage;
class UGameplayEffect;

/**
 * 가드 어빌리티 (Hold — 입력 유지 중 활성).
 *
 * 흐름:
 *  1) 활성화 직후 GE_PerfectGuardWindow 적용 (SetByCaller Duration = PerfectGuardWindow)
 *     → Souls.Status.Guard.Perfect 태그가 짧게 유지되다 자동 만료 (퍼펙트 가드 판정 윈도우)
 *  2) Souls.Status.Guard.Active는 ActivationOwnedTags로 자동 부여/제거 → ABP GuardState 전환용
 *  3) ExecCalc 판정 결과를 DefenseComponent가 이벤트로 쏘면 수신:
 *     - Event.Defense.GuardHit      → 플린치 몽타주 GuardHitSection 고정 (가드 유지)
 *     - Event.Defense.PerfectGuard  → 패리 몽타주 + GE_CounterWindow 적용
 *       (26.11.26 - ParryComboResetTime 안에 연속 성공하면 ParrySections를 번갈아 재생)
 *  4) 입력 해제(WaitInputRelease) → EndAbility. 퍼펙트 윈도우 GE 핸들은 EndAbility에서 반드시 제거
 *     (가드 온오프 반복 시 이전 윈도우 GE 중복 잔류 방지 )
 *
 * ActivationGroup = Independent — 공격 차단은 공격 어빌리티 쪽 ActivationBlockedTags(Guard.Active)로 처리
 */
UCLASS()
class GAS_PROJECT_API ULeeGameplayAbility_Guard : public ULeeGameplayAbility
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_Guard(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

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

	/** 26.11.08 추가 - 퍼펙트 판정 시간(초). AI 평가기가 PerfectGuardLeadTime 설정 검사에 쓴다 */
	float GetPerfectGuardWindow() const { return PerfectGuardWindow; }
	
	
private:
	/** 일반 가드 피격 이벤트 수신 → 플린치 몽타주 재생 (가드 유지) */
	UFUNCTION()
	void OnGuardHitEventReceived(FGameplayEventData Payload);

	/** 퍼펙트 가드 이벤트 수신 → 패리 몽타주 + 반격 윈도우 GE 적용 */
	UFUNCTION()
	void OnPerfectGuardEventReceived(FGameplayEventData Payload);

	/** 가드 입력 해제 → 어빌리티 종료 */
	UFUNCTION()
	void OnInputReleased(float TimeHeld);

	/** 26.11.08 추가 - 가드를 든 채 퍼펙트 판정 시간을 다시 연다 (AI 방패 적 전용, 플레이어는 보내는 곳 없음) */
	UFUNCTION()
	void OnRefreshPerfectWindowEventReceived(FGameplayEventData Payload);

	/** SetByCaller Duration 방식 GE 적용 헬퍼 */
	FActiveGameplayEffectHandle ApplyDurationEffect(TSubclassOf<UGameplayEffect> EffectClass, float Duration);

	/** 26.11.26 추가 - 퍼펙트 가드 섹션 선택. ParryComboResetTime 안의 연속 성공이면 다음 섹션, 아니면 첫 섹션 */
	FName PickParrySection();

	/** 26.11.26 추가 - 몽타주 재생 공통 헬퍼 (플린치/패리 공용). 몽타주에 섹션이 없으면 처음부터 재생, 가드를 떼도 끝까지 재생 */
	void PlayGuardMontage(UAnimMontage* Montage, FName Section);

	/** 퍼펙트 가드 윈도우 GE 핸들 — EndAbility에서 반드시 제거*/
	FActiveGameplayEffectHandle PerfectGuardWindowHandle;

	/** 26.11.26 추가 - 다음 퍼펙트 가드에 쓸 ParrySections 번호. 가드를 뗐다 눌러도 유지된다 (InstancedPerActor) */
	int32 NextParrySectionIndex = 0;

	/** 26.11.26 추가 - 마지막 퍼펙트 가드 시각(월드 시간, 초). 연속 성공 판정용 */
	float LastParryTime = -1000.0f;

protected:
	/** 가드 시작 후 퍼펙트 판정 윈도우 (초) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard", meta = (ClampMin = "0.0"))
	float PerfectGuardWindow = 0.2f;

	/** 퍼펙트 가드 성공 시 반격 윈도우 지속시간 (초) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard", meta = (ClampMin = "0.0"))
	float CounterWindowDuration = 0.5f;

	/** 일반 가드 피격 플린치 몽타주 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Montage")
	TObjectPtr<UAnimMontage> GuardFlinchMontage;

	/** 퍼펙트 가드(패리) 몽타주 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Montage")
	TObjectPtr<UAnimMontage> GuardParryMontage;

	/** 26.11.26 추가 - 일반 가드 피격 때 재생할 플린치 몽타주 섹션 (고정). 몽타주에 없으면 처음부터 재생 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Montage")
	FName GuardHitSection = TEXT("RightFootBack");

	/** 26.11.26 추가 - 퍼펙트 가드를 연속 성공할 때 번갈아 재생할 패리 몽타주 섹션 순서. 몽타주에 없는 섹션은 처음부터 재생 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Montage")
	TArray<FName> ParrySections = { TEXT("RightFootBack"), TEXT("LeftFootBack") };

	/** 26.11.26 추가 - 이전 퍼펙트 가드 뒤 이 시간(초) 안에 다시 성공하면 다음 섹션, 넘으면 첫 섹션부터 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Montage", meta = (ClampMin = "0.0"))
	float ParryComboResetTime = 1.5f;

	/** 퍼펙트 가드 윈도우 GE. BP에서 GE_PerfectGuardWindow 지정 (Duration = SetByCaller Souls.SetByCaller.Duration) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Effect")
	TSubclassOf<UGameplayEffect> PerfectGuardWindowEffect;

	/** 반격 윈도우 GE. BP에서 GE_CounterWindow 지정 (Duration = SetByCaller Souls.SetByCaller.Duration) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Effect")
	TSubclassOf<UGameplayEffect> CounterWindowEffect;

};
