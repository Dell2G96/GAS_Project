// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/GameFrameworkComponent.h"
#include "GameplayEffectTypes.h"

#include "LeeHealthComponent.generated.h"



DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FLeeHealth_DeathEvent, AActor*, OwningActor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FLeeHealth_AttributeChanged, ULeeHealthComponent* , HealthComponent, float, OldValue, float ,NewValue, AActor*, Instigator);

UENUM(BlueprintType)
enum class ELeeDeathState : uint8
{
	NotDead = 0,
	DeathStarted,
	DeathFinished,
};




UCLASS(Blueprintable, Blueprintable,Meta=(BlueprintSpawnableComponent))
class GAS_PROJECT_API ULeeHealthComponent : public UGameFrameworkComponent
{
	GENERATED_BODY()
public:
	ULeeHealthComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UFUNCTION(BlueprintPure, Category="Lee|Health")
	static ULeeHealthComponent* FindHealthComponent(const AActor* Actor)
	{
		return (Actor ? Actor->FindComponentByClass<ULeeHealthComponent>() : nullptr);
	}

	UFUNCTION(BlueprintCallable, Category="Lee|Health")
	void InitializeWithAbilitySystem(class ULeeAbilitySystemComponent* InASC);

	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	void UninitializeFromAbilitySystem();


	UFUNCTION(BlueprintCallable, Category="Lee|Health")
	float GetHealth() const;

	UFUNCTION(BlueprintCallable, Category="Lee|Health")
	float GetMaxHealth() const;

	UFUNCTION(BlueprintCallable, Category="Lee|Health")
	float GetHealthNormalized() const;
	
	// Returns the current health value.
	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	float GetStamina() const;

	// Returns the current maximum health value.
	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	float GetMaxStamina() const;

	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	float GetStaminaNormalized() const;

	// 26.10.30 추가 - 에스트 남은 횟수 / 최대 횟수 (HUD 표시용)
	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	float GetEstusCharges() const;

	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	float GetMaxEstusCharges() const;

	// 26.12.11 추가 - 스킬 자원 FP / 최대 FP (구슬 HUD 표시용)
	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	float GetFP() const;

	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	float GetMaxFP() const;

	UFUNCTION(BlueprintCallable, Category = "Lee|Health")
	ELeeDeathState GetDeathState() const { return DeathState; }

	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Lee|Health", Meta = (ExpandBoolAsExecs = "ReturnValue"))
	bool IsDeadOrDying() const { return (DeathState > ELeeDeathState::NotDead); }

	virtual void StartDeath();

	// 26.11.02 추가 - 데미지 없이 사망 이벤트를 보낸다 (넉다운 시간 초과 / 전멸 처리, 서버 전용)
	void TriggerDeathWithoutDamage();

	// 26.11.02 추가 - Health를 지정 값으로 바로 설정한다 (넉다운 임시 HP / 부활 HP, 서버 전용)
	void SetHealthDirect(float NewHealth);

	// Ends the death sequence for the owner.
	virtual void FinishDeath();
	
	
	void UninitializeAbilitySystem();

	void HandleHealthChanged(const FOnAttributeChangeData& ChangeData);


	//26.03.19 추가
	virtual void DamageSelfDestruct(bool bFellOutOfWorld = false);

	UPROPERTY(BlueprintAssignable)
	FLeeHealth_AttributeChanged OnHealthChanged;

	
public:



	// Delegate fired when the max health value has changed. This is called on the client but the instigator may not be valid
	UPROPERTY(BlueprintAssignable)
	FLeeHealth_AttributeChanged OnMaxHealthChanged;

	UPROPERTY(BlueprintAssignable)
	FLeeHealth_AttributeChanged OnStaminaChanged;

	// Delegate fired when the max health value has changed. This is called on the client but the instigator may not be valid
	UPROPERTY(BlueprintAssignable)
	FLeeHealth_AttributeChanged OnMaxStaminaChanged;

	// 26.10.30 추가 - 에스트 횟수가 바뀌었을 때 (마시기 / 휴식 / 부활). HUD 위젯이 바인딩
	UPROPERTY(BlueprintAssignable)
	FLeeHealth_AttributeChanged OnEstusChargesChanged;

	// 26.12.11 추가 - FP가 바뀌었을 때 (퍼펙트 성공 / 스킬 사용 / 복원). 구슬 HUD 위젯이 바인딩
	UPROPERTY(BlueprintAssignable)
	FLeeHealth_AttributeChanged OnFPChanged;

	// Delegate fired when the death sequence has started.
	UPROPERTY(BlueprintAssignable)
	FLeeHealth_DeathEvent OnDeathStarted;

	// Delegate fired when the death sequence has finished.
	UPROPERTY(BlueprintAssignable)
	FLeeHealth_DeathEvent OnDeathFinished;

	// 26.03.21 추가
protected:
	virtual void OnUnregister() override;
	
	void ClearGameplayTags();

	virtual void HandleHealthChanged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue);
	virtual void HandleMaxHealthChanged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue);
	virtual void HandleStaminaChanged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue);
	virtual void HandleMaxStaminaChanged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue);
	virtual void HandleEstusChargesChanged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue);
	// 26.12.11 추가 - FP 변경 → HUD 알림 + 필드일 때만 저장 캐시 기록
	virtual void HandleFPChanged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue);
	virtual void HandleOutOfHealth(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue);

	// 26.11.02 추가 - 보스전에서 넉다운이 가능하면 넉다운 이벤트를 보내고 true (사망 처리를 건너뜀)
	bool TryEnterDowned(AActor* DamageInstigator);

	// 26.10.30 추가 - 이 Pawn이 서버의 로컬 플레이어일 때만 세이브 Subsystem 반환 (자기 PC의 자기 진행만 저장, 몹/원격 플레이어는 nullptr)
	class ULeeSaveSubsystem* GetSaveSubsystemForLocalPlayer() const;

	// 26.12.11 추가 - 위 조건 + 보스전(MultiplayerBoss)이 아닐 때만 반환. FP는 필드 값만 저장·복원한다
	// (리슨 호스트는 보스맵에서도 위 조건을 만족하므로, 보스전 FP가 필드 세이브에 섞이지 않게 따로 거른다)
	class ULeeSaveSubsystem* GetFieldSaveSubsystem() const;

protected:
	
	UPROPERTY()
	TObjectPtr<class ULeeAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY()
	TObjectPtr<const class ULeeSoulsStatSet> HealthSet;

	UPROPERTY()
	ELeeDeathState DeathState;

	
};
