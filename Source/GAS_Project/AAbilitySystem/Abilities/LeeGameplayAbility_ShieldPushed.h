// 26.12.01 신규 - 방패에 붙잡혀 밀려가는 피해자 어빌리티

#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility.h"
#include "LeeGameplayAbility_ShieldPushed.generated.h"

class UCurveFloat;
class UAnimMontage;

/**
 * 방패 밀치기에 붙잡힌 피해자 쪽 어빌리티 (GameplayEvent 트리거형).
 * 공격자 정면 HoldDistance 위치를 루트모션(MoveToActorForce)으로 계속 따라가서, 방패에 붙은 채 함께 밀려간다.
 * 놓기 이벤트(Souls.Events.Combat.ShieldPushRelease)나 퍼펙트 가드가 오면 끝난다. 잡혀 있는 동안 구르기는 막힌다.
 */
UCLASS()
class GAS_PROJECT_API ULeeGameplayAbility_ShieldPushed : public ULeeGameplayAbility
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_ShieldPushed(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/**
	 * [서버] 피해자를 붙잡는다. 잡을 수 없는 상태(사망·무적·슈퍼아머·띄워짐)면 보내지 않는다.
	 * 반환값: 실제로 붙잡혔는지 (피해자 어빌리티가 켜져 Status.ShieldPushed가 붙었는지)
	 */
	static bool TryGrab(AActor* AttackerActor, AActor* VictimActor, float HoldDistance, float Duration);

	/** [서버] 붙잡힌 피해자를 놓는다 (피해자 어빌리티 종료) */
	static void Release(AActor* AttackerActor, AActor* VictimActor);

protected:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	/**
	 * 시간 비율(0~1) → 이동 비율(0~1) 커브. 엔진의 MoveToActorForce는 "출발점→목표점" 사이를 시간 비율만큼만 가기 때문에
	 * 비워 두면 피해자가 방패보다 뒤처진다. (0,0)→(0.1,1)→(1,1)처럼 초반에 1로 올라가는 커브를 넣으면 방패에 바로 붙는다.
	 * 커브 에셋은 네트워크로 같은 것을 가리켜야 하므로 런타임 생성 대신 에셋으로 지정한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|ShieldPushed")
	TObjectPtr<UCurveFloat> FollowTimeCurve;

	/**
	 * 26.12.01 추가 - 잡혀 있는 동안 한 번 재생할 밀림 몽타주 (놓일 때 정지). 가드 중이면 재생하지 않고 가드 자세를 유지한다.
	 * 반드시 루트모션이 없는 애니여야 한다 — 애니 루트모션은 엔진에서 밀치기 루트모션보다 우선해 방패에서 떨어지게 만든다
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|ShieldPushed")
	TObjectPtr<UAnimMontage> PushedMontage;

	// 루트모션 시간이 다 됐을 때 (놓기 이벤트가 오지 않은 경우의 안전장치)
	UFUNCTION()
	void OnFollowFinished(bool bDestinationReached, bool bTimedOut, FVector FinalTargetLocation);

	// 26.12.01 추가 - 밀림 몽타주를 처음부터 재생 (가드 중이면 생략)
	void PlayPushedMontage();

	// 26.12.01 추가 - 잡혀 있는 동안 맞을 때마다 밀림 몽타주 다시 재생
	UFUNCTION()
	void OnShieldPushHit(FGameplayEventData Payload);

	// 놓기 이벤트 또는 퍼펙트 가드 이벤트 수신
	UFUNCTION()
	void OnReleaseEventReceived(FGameplayEventData Payload);
};
