
#pragma once

#include "CoreMinimal.h"
#include "LeeGameplayAbility.h"
#include "LeeGameplayAbility_HitReaction.generated.h"

class UAnimMontage;

/**
 * 히트 리액션 어빌리티 (GameplayEvent 트리거형) — 연출 전용, 상태(그로기 GE)는 DefenseComponent가 관리.
 *
 * 트리거 이벤트 5종 → 몽타주 분기:
 *  - Souls.Events.Combat.Parried      → 패리당함 몽타주 + 방어자 방향 모션워핑
 *  - Souls.Events.Combat.HitReact     → 일반 경직 몽타주 (방향 섹션, 제자리)
 *  - Souls.Events.Combat.HitReactHeavy → 강공격 경직 몽타주 (방향 섹션 + 루트모션 넉백)
 *  - Souls.Events.Combat.GuardBreak   → 가드 브레이크 몽타주
 *  - Souls.Events.Combat.PostureBreak → 체간 붕괴(무릎 꿇기) 몽타주
 *
 * ActivationGroup = Exclusive_Replaceable. 공격 중(Exclusive_Blocking)인 대상은
 * DefenseComponent가 이벤트 발송 전에 Exclusive 어빌리티를 먼저 취소해 슬롯을 비워준다
 * 그로기 몽타주도 재생해야 하므로 Groggy를 ActivationBlockedTags로 막지 않는다.
 *
 * 가드브레이크 → 그로기 체인:
 *  GuardBreak 몽타주가 끝나면 DefenseComponent::EnterGroggy()를 호출한다.
 *  → GE_Groggy 적용 + PostureBreak 이벤트 발송 → 이 어빌리티가 재트리거되어 그로기 몽타주(loop) 재생.
 *  그로기 몽타주는 loop이라 스스로 끝나지 않으므로, Status.Groggy 태그가 제거될 때 어빌리티를 종료해 끊는다.
 */
UCLASS()
class GAS_PROJECT_API ULeeGameplayAbility_HitReaction : public ULeeGameplayAbility
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_HitReaction(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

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
	
private:
	/** 트리거 이벤트 태그로 재생할 몽타주 선택 */
	UAnimMontage* SelectMontageForEvent(const FGameplayTag& EventTag) const;

	FName SelectStaggerSection(const AActor* Avatar, const AActor* Attacker) const;

	UFUNCTION()
	void OnMontageFinished();

	/** 그로기 GE 만료(Status.Groggy 제거) — loop 몽타주를 끊고 어빌리티 종료 */
	UFUNCTION()
	void OnGroggyTagRemoved();

	/** 이번 활성화를 트리거한 이벤트 태그. 몽타주 종료 시 후속 처리(가드브레이크→그로기 체인) 분기에 사용 */
	FGameplayTag ActiveEventTag;

	/** 26.11.13 - 그로기가 끝나 End 섹션(일어나기)을 재생 중인지. 이때는 몽타주가 끝나면 어빌리티를 종료한다 */
	bool bPlayingGroggyEnd = false;

	/** 26.11.29 - 이번에 재생 중인 그로기 몽타주 (일반 / 누운 그로기 중 하나). End 섹션 검사에 사용 */
	TObjectPtr<UAnimMontage> ActiveGroggyMontage;

	/** 26.11.29 - 누운 그로기로 Status.DownGroggy를 붙였는지 (EndAbility에서 뗀다) */
	bool bAddedDownGroggyTag = false;

	/** 26.11.29 - Status.DownGroggy를 서버 태그 + 복제 태그로 붙이거나 뗀다 (처형하는 클라이언트도 볼 수 있도록) */
	void SetDownGroggyTag(bool bAdd);

protected:
	/** 패리당함 몽타주 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	TObjectPtr<UAnimMontage> ParriedReactionMontage;

	/** 일반 경직 몽타주 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	TObjectPtr<UAnimMontage> StaggerReactionMontage;

	/** 강공격 경직 몽타주 (루트모션 포함, Front/Back/Left/Right 섹션은 StaggerReactionMontage와 동일 규약) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	TObjectPtr<UAnimMontage> HeavyStaggerReactionMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	FName StaggerFrontSection = TEXT("Front");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	FName StaggerBackSection = TEXT("Back");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	FName StaggerLeftSection = TEXT("Left");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	FName StaggerRightSection = TEXT("Right");

	/** 가드 브레이크 몽타주 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	TObjectPtr<UAnimMontage> GuardBreakReactionMontage;

	/** 체간 붕괴(무릎 꿇기) 몽타주 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	TObjectPtr<UAnimMontage> GroggyReactionMontage;

	/**
	 * 26.11.13 추가 - 그로기가 끝날 때 재생할 섹션 이름 (일어나기 등).
	 * 그로기 몽타주에 이 섹션이 있으면 그로기 종료 시 이 섹션으로 넘어가 끝까지 재생하고,
	 * 없으면 지금처럼 바로 끊는다. (섹션 연결: Default → Loop → Loop 반복, End는 연결하지 않음)
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	FName GroggyEndSection = TEXT("End");

	/**
	 * 26.11.29 추가 - 누운 채 그로기 몽타주 (띄워졌다가 스태미나 0으로 착지했을 때).
	 * 섹션 규약은 GroggyReactionMontage와 같다 (Loop 반복, 그로기 종료 시 GroggyEndSection = 일어나기).
	 * 비어 있으면 누운 상태여도 GroggyReactionMontage를 쓰고, 이때는 누운 처형도 쓰지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|Montage")
	TObjectPtr<UAnimMontage> DownGroggyReactionMontage;

	/** 패리당함 몽타주의 Motion Warping 윈도우가 참조할 워프 타겟 이름 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction")
	FName WarpTargetName = TEXT("ParriedWarp");

	/** 26.11.25 추가 - 패리당함 몽타주가 끝난 뒤 잠깐 공격하지 않게 할지 (일반 Enemy BP에서 켬. 보스·플레이어는 끔) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|ParryRecovery")
	bool bApplyParryRecovery = false;

	/** 26.11.25 추가 - 공격 대기 시간 최소(초). 이 범위에서 랜덤 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|ParryRecovery", meta = (EditCondition = "bApplyParryRecovery", ClampMin = "0.0"))
	float ParryRecoveryMin = 0.5f;

	/** 26.11.25 추가 - 공격 대기 시간 최대(초) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|HitReaction|ParryRecovery", meta = (EditCondition = "bApplyParryRecovery", ClampMin = "0.0"))
	float ParryRecoveryMax = 1.5f;

private:
	/** 26.11.25 추가 - [서버] Status.ParryRecovery 태그를 붙이고 (몽타주 길이 + 랜덤 대기) 뒤 떼는 타이머를 건다
	 *  26.11.26 수정 - 패리당하는 순간 호출한다 (몽타주가 다른 리액션에 끊겨도 대기가 빠지지 않게) */
	void StartParryRecovery(float MontageDuration);

	FTimerHandle ParryRecoveryTimerHandle;

};
