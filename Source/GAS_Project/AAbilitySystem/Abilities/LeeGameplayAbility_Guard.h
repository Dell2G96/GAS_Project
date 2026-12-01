// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility.h"
#include "ActiveGameplayEffectHandle.h"
#include "LeeGameplayAbility_Guard.generated.h"

class UAnimMontage;
class UGameplayEffect;

/**
 * 26.11.29 추가 - 방향별 패리 표의 한 줄. "칼이 들어온 쪽" 각도와 그 방향에서 재생할 패리 몽타주 섹션.
 * 각도: 방어자 기준 0 = 오른쪽, 90 = 위, 180 = 왼쪽, -90 = 아래
 */
USTRUCT(BlueprintType)
struct FLeeParryDirectionSection
{
	GENERATED_BODY()

	/** 이 줄의 기준 각도(도). 들어온 각도와 가장 가까운 줄이 선택된다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Parry", meta = (ClampMin = "-180.0", ClampMax = "180.0"))
	float Angle = 90.0f;

	/** 재생할 패리 몽타주 섹션 이름 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Parry")
	FName Section;
};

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
 *       (26.11.29 - 이벤트 EventMagnitude의 "칼이 들어온 쪽" 각도로 ParryDirectionSections에서 섹션 선택, 없으면 DefaultParrySection)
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

	/**
	 * 26.11.29 수정 - 퍼펙트 가드 섹션 선택 (연속 성공 번갈이 → 방향 선택으로 교체).
	 * Angle과 가장 가까운 ParryDirectionSections 줄의 섹션. 각도가 없거나 표가 비면 DefaultParrySection.
	 * 서버와 소유 클라가 같은 각도를 받으므로 결과도 같다
	 */
	FName PickParrySection(float Angle) const;

	/** 26.11.26 추가 - 몽타주 재생 공통 헬퍼 (플린치/패리 공용). 몽타주에 섹션이 없으면 처음부터 재생, 가드를 떼도 끝까지 재생 */
	void PlayGuardMontage(UAnimMontage* Montage, FName Section);

	/** 퍼펙트 가드 윈도우 GE 핸들 — EndAbility에서 반드시 제거*/
	FActiveGameplayEffectHandle PerfectGuardWindowHandle;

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

	/**
	 * 26.11.29 추가 - 방향별 패리 표. 칼이 들어온 쪽 각도와 가장 가까운 줄의 섹션을 재생한다.
	 * 비워 두면 항상 DefaultParrySection (Enemy 가드처럼 섹션이 하나뿐인 몽타주)
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Montage")
	TArray<FLeeParryDirectionSection> ParryDirectionSections;

	/** 26.11.29 추가 - 방향을 모를 때(찌르기·투사체·표 없음) 재생할 패리 섹션. 몽타주에 없으면 처음부터 재생 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Montage")
	FName DefaultParrySection = TEXT("RightFootBack");

	/** 퍼펙트 가드 윈도우 GE. BP에서 GE_PerfectGuardWindow 지정 (Duration = SetByCaller Souls.SetByCaller.Duration) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Effect")
	TSubclassOf<UGameplayEffect> PerfectGuardWindowEffect;

	/** 반격 윈도우 GE. BP에서 GE_CounterWindow 지정 (Duration = SetByCaller Souls.SetByCaller.Duration) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Guard|Effect")
	TSubclassOf<UGameplayEffect> CounterWindowEffect;

};
