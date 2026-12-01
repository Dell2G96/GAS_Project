// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeGameplayAbility.h"
#include "GAS_Project/AInteraction/InteractionOption.h"
#include "LeeGameplayAbility_Interact.generated.h"

class UIndicatorDescriptor;
class UObject;
class UUserWidget;
struct FFrame;
struct FGameplayAbilityActorInfo;
struct FGameplayEventData;

/** 26.11.30 추가 - F 키를 눌렀을 때 실행할 것 (상호작용·처형 중재 결과) */
enum class ELeeInteractChoice : uint8
{
	None,			// 둘 다 없음
	Interaction,	// 조준된 상호작용 대상
	Finisher,		// 처형·암살
};

/**
 * 상호작용 어빌리티 (Lyra Interact 클론, OnSpawn 상시 실행).
 * 26.11.30 - F 키에서 처형도 함께 맡는다: 둘 다 가능하면 화면 중앙(조준 방향)에 더 가까운 쪽을 실행하고,
 *            진 쪽 프롬프트(상호작용 인디케이터 / W_FinishPrompt)는 숨긴다.
 */
UCLASS(Abstract)
class GAS_PROJECT_API ULeeGameplayAbility_Interact : public ULeeGameplayAbility
{
	GENERATED_BODY()

public:
	ULeeGameplayAbility_Interact(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	// 26.11.30 추가 - 프롬프트 중재 타이머 정리
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	UFUNCTION(BlueprintCallable)
	void UpdateInteractions(const TArray<FInteractionOption>& InteractiveOptions );

	UFUNCTION(BlueprintCallable)
	void TriggerInteraction();

private:
	/**
	 * 26.11.30 추가 - F 키 중재. 처형 후보와 조준된 상호작용 후보 중 무엇을 실행할지 고른다.
	 * 둘 다 있으면 조준 방향(ControlRotation)과의 각도가 작은 쪽, 차이가 FinisherPriorityAngleDeg 이내면 처형.
	 * 내 처형이 진행 중이면 None.
	 * ControlRotation·폰 위치는 서버와 조종 클라가 같은 값을 가지므로 양쪽 결과가 같다
	 */
	ELeeInteractChoice ChooseAction(FGameplayAbilitySpecHandle& OutFinisherHandle, AActor*& OutFinisherTarget) const;

	/** 26.11.30 추가 - 이 캐릭터가 가진 처형 어빌리티로 지금 처형 가능한 대상을 찾는다 (없으면 nullptr) */
	AActor* FindFinisherCandidate(FGameplayAbilitySpecHandle& OutFinisherHandle) const;

	/** 26.11.30 리뷰 반영 - 내 처형 어빌리티가 실행 중인지 (실행 중이면 F 무시·상호작용 인디케이터 숨김) */
	bool IsFinisherActive() const;

	/** 26.11.30 추가 - 조준 방향과 대상 사이 각도(도). 조준 정보가 없으면 0 */
	float GetAimAngleTo(const AActor* Target) const;

	/** 26.11.30 추가 - [로컬] 주기적으로 중재해 진 쪽 프롬프트를 숨긴다 */
	void UpdatePromptArbitration();

	/** 26.11.30 추가 - [로컬] 처형 프롬프트 숨김 요청을 바뀔 때만 보낸다 */
	void SetFinisherPromptSuppressed(bool bSuppress);

	FTimerHandle PromptArbitrationTimerHandle;
	bool bFinisherPromptSuppressed = false;

protected:
	/** 26.11.30 추가 - 처형과 상호작용의 조준 각도 차이가 이 값(도) 이내면 처형 우선 (그로기는 짧아서 놓치지 않게) */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Interact", meta = (ClampMin = "0.0", ClampMax = "90.0"))
	float FinisherPriorityAngleDeg = 5.0f;

protected:
	UPROPERTY(BlueprintReadWrite)
	TArray<FInteractionOption> CurrentOptions;
	
	UPROPERTY()
	TArray<TObjectPtr<UIndicatorDescriptor>> Indicators;
	
protected:
	UPROPERTY(EditDefaultsOnly)
	float InteractionScanRate = 0.1f;
	
	UPROPERTY(EditDefaultsOnly)
	float InteractionScanRange = 500;
	
	UPROPERTY(EditDefaultsOnly)
	TSoftClassPtr<UUserWidget> DefaultInteractionWidgetClass;
	
};
