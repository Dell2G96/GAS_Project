// Fill out your copyright notice in the Description page of Project Settings.


#include "LeeHealthComponent.h"

#include "GameplayEffectExtension.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "LeeCharacter.h"
#include "Animation/AnimMontage.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AAbilitySystem/LeeAbilitySystemComponent.h"
#include "GAS_Project/AAbilitySystem/AttributeSets/LeeHealthSet.h"
#include "GAS_Project/AMessage/LeeVerbMessage.h"
#include "GAS_Project/AMessage/LeeVerbMessageHelpers.h"
#include "GAS_Project/System/LeeAssetManager.h"
#include "GAS_Project/System/LeeGameData.h"
#include "GameFramework/PlayerState.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"
#include "GAS_Project/ASaveGame/LeeSaveSubsystem.h"
#include "GAS_Project/GameModes/LeeBossPartySubsystem.h"

ULeeHealthComponent::ULeeHealthComponent(const FObjectInitializer& ObjectInitializer)
	:Super(ObjectInitializer)
{
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bCanEverTick =false;

	SetIsReplicatedByDefault(true);

	AbilitySystemComponent = nullptr;
	HealthSet = nullptr;
	DeathState = ELeeDeathState::NotDead;
	
}

void ULeeHealthComponent::OnUnregister()
{
	UninitializeFromAbilitySystem();
	
	Super::OnUnregister();
}

void ULeeHealthComponent::InitializeWithAbilitySystem(class ULeeAbilitySystemComponent* InASC)
{
	AActor* Owner = GetOwner();
	check(Owner);

	if (AbilitySystemComponent)
	{
		UE_LOG(LogLee, Error, TEXT("LeeHealthComponent: Health component for owner [%s] has already been initialized with an ability system."), *GetNameSafe(Owner));
		return;
	}

	AbilitySystemComponent = InASC;
	if (!AbilitySystemComponent)
	{
		UE_LOG(LogLee, Error, TEXT("LeeHealthComponent: Cannot initialize health component for owner [%s] with NULL ability system."), *GetNameSafe(Owner));
		return;
	}

	HealthSet = AbilitySystemComponent->GetSet<ULeeSoulsStatSet>();
	if (!HealthSet)
	{
		UE_LOG(LogLee, Error, TEXT("LeeHealthComponent: Cannot initialize health component for owner [%s] with NULL health set on the ability system."), *GetNameSafe(Owner));
		return;
	}

	HealthSet->OnMaxHealthChanged.AddUObject(this, &ThisClass::HandleMaxHealthChanged);
	HealthSet->OnHealthChanged.AddUObject(this, &ThisClass::HandleHealthChanged);
	HealthSet->OnMaxStaminaChanged.AddUObject(this, &ThisClass::HandleMaxStaminaChanged);
	HealthSet->OnStaminaChanged.AddUObject(this, &ThisClass::HandleStaminaChanged);
	HealthSet->OnOutOfHealth.AddUObject(this, &ThisClass::HandleOutOfHealth);
	HealthSet->OnEstusChargesChanged.AddUObject(this, &ThisClass::HandleEstusChargesChanged);
	HealthSet->OnFPChanged.AddUObject(this, &ThisClass::HandleFPChanged);


	AbilitySystemComponent->SetNumericAttributeBase(ULeeSoulsStatSet::GetHealthAttribute(), HealthSet->GetMaxHealth());
	AbilitySystemComponent->SetNumericAttributeBase(ULeeSoulsStatSet::GetStaminaAttribute(), HealthSet->GetMaxStamina());
	// 26.10.30 추가 - 부활(새 Pawn 초기화) 시 에스트도 최대 횟수로 충전
	// 26.10.30 수정 - 게임 시작 후 첫 스폰만 세이브에 저장된 횟수 사용, 시작 값은 세이브 캐시에도 기록
	float StartEstusCharges = HealthSet->GetMaxEstusCharges();
	ULeeSaveSubsystem* SaveSubsystem = GetSaveSubsystemForLocalPlayer();
	if (SaveSubsystem && SaveSubsystem->ConsumeSavedEstusCharges(StartEstusCharges))
	{
		StartEstusCharges = FMath::Clamp(StartEstusCharges, 0.0f, HealthSet->GetMaxEstusCharges());
	}
	AbilitySystemComponent->SetNumericAttributeBase(ULeeSoulsStatSet::GetEstusChargesAttribute(), StartEstusCharges);
	if (SaveSubsystem)
	{
		SaveSubsystem->UpdateEstusCharges(StartEstusCharges);
	}

	// 26.12.11 추가 - 필드에서는 초기화될 때마다 저장 캐시의 FP로 복원한다 (1회 제한 없음).
	// 필드에서는 FP가 바뀔 때마다 캐시도 갱신되므로 부활 때 다시 넣어도 값이 같고, 원정에서 돌아와 새 ASC가 생겨도 필드 값을 되찾는다.
	// 보스전(호스트·게스트)과 게스트의 서버 복제본은 건드리지 않는다 → 새 PlayerState의 기본값 0에서 시작
	if (ULeeSaveSubsystem* FieldSaveSubsystem = GetFieldSaveSubsystem())
	{
		const float SavedFP = FMath::Clamp(FieldSaveSubsystem->GetSavedFP(), 0.0f, HealthSet->GetMaxFP());
		AbilitySystemComponent->SetNumericAttributeBase(ULeeSoulsStatSet::GetFPAttribute(), SavedFP);
		UE_LOG(LogLee, Log, TEXT("[FP] %s 필드 FP 복원 %.0f"), *GetNameSafe(Owner), SavedFP);
	}

	ClearGameplayTags();

	OnHealthChanged.Broadcast(this, HealthSet->GetHealth(), HealthSet->GetHealth(), nullptr);
	OnMaxHealthChanged.Broadcast(this, HealthSet->GetMaxHealth(), HealthSet->GetMaxHealth(), nullptr);
	OnStaminaChanged.Broadcast(this, HealthSet->GetStamina(), HealthSet->GetStamina(), nullptr);
	OnMaxStaminaChanged.Broadcast(this, HealthSet->GetMaxStamina(), HealthSet->GetMaxStamina(), nullptr);
	OnEstusChargesChanged.Broadcast(this, HealthSet->GetEstusCharges(), HealthSet->GetEstusCharges(), nullptr);
	OnFPChanged.Broadcast(this, HealthSet->GetFP(), HealthSet->GetFP(), nullptr);
}


void ULeeHealthComponent::UninitializeFromAbilitySystem()
{
	ClearGameplayTags();

	if (HealthSet)
	{
		HealthSet->OnHealthChanged.RemoveAll(this);
		HealthSet->OnMaxHealthChanged.RemoveAll(this);
		HealthSet->OnStaminaChanged.RemoveAll(this);
		HealthSet->OnMaxStaminaChanged.RemoveAll(this);
		HealthSet->OnOutOfHealth.RemoveAll(this);
		HealthSet->OnEstusChargesChanged.RemoveAll(this);
		HealthSet->OnFPChanged.RemoveAll(this);
	}

	HealthSet = nullptr;
	AbilitySystemComponent = nullptr;
}

void ULeeHealthComponent::ClearGameplayTags()
{
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(MyTags::Souls::Status_Death_Dying, 0);
		AbilitySystemComponent->SetLooseGameplayTagCount(MyTags::Souls::Status_Death_Dead, 0);
		// 26.11.13 추가 - Move Lock 구간 도중 사망하면 NotifyEnd가 안 와서 태그가 남을 수 있다.
		// 플레이어 ASC는 PlayerState에 있어 리스폰 후에도 남으므로, 폰 초기화·해제 때 함께 지운다
		AbilitySystemComponent->SetLooseGameplayTagCount(MyTags::Souls::Status_MoveLock, 0);
		// 26.11.29 추가 - 이동 취소 구간(Lee Move Cancel Window) 태그도 같은 이유로 지운다
		AbilitySystemComponent->SetLooseGameplayTagCount(MyTags::Souls::Status_MoveCancelable, 0);
	}
}

float ULeeHealthComponent::GetHealth() const
{
	return (HealthSet ? HealthSet->GetHealth() : 0.f);
}


float ULeeHealthComponent::GetMaxHealth() const
{
	return ( HealthSet ? HealthSet->GetMaxHealth() : 0.f );
}

float ULeeHealthComponent::GetHealthNormalized() const
{
	if (HealthSet)
	{
		const float Health = HealthSet->GetHealth();
		const float MaxHealth = HealthSet->GetMaxHealth();
		return ((MaxHealth > 0.f) ? (Health / MaxHealth) : 0.f);
	}
	return 0.f;
}


float ULeeHealthComponent::GetStamina() const
{
	return (HealthSet ? HealthSet->GetStamina() : 0.0f);
}

float ULeeHealthComponent::GetMaxStamina() const
{
	return (HealthSet ? HealthSet->GetMaxStamina() : 0.0f);

}

float ULeeHealthComponent::GetStaminaNormalized() const
{
	if (HealthSet)
	{
		const float Stamina = HealthSet->GetStamina();
		const float MaxStamina = HealthSet->GetMaxStamina();

		return ((MaxStamina > 0.0f) ? (Stamina / MaxStamina) : 0.0f);
	}

	return 0.0f;
}

// 에스트 남은 횟수 반환 (스탯셋이 없으면 0)
float ULeeHealthComponent::GetEstusCharges() const
{
	return (HealthSet ? HealthSet->GetEstusCharges() : 0.0f);
}

// 에스트 최대 횟수 반환 (스탯셋이 없으면 0)
float ULeeHealthComponent::GetMaxEstusCharges() const
{
	return (HealthSet ? HealthSet->GetMaxEstusCharges() : 0.0f);
}

// 스탯셋의 에스트 횟수 변경을 BP 델리게이트로 전달 (HUD 갱신용)
void ULeeHealthComponent::HandleEstusChargesChanged(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	OnEstusChargesChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);

	// 26.10.30 추가 - 플레이어의 에스트 횟수를 세이브 캐시에 기록 (게임 종료 시 저장)
	if (ULeeSaveSubsystem* SaveSubsystem = GetSaveSubsystemForLocalPlayer())
	{
		SaveSubsystem->UpdateEstusCharges(NewValue);
	}
}

// 26.12.11 추가 - 현재 FP (구슬 HUD 표시용)
float ULeeHealthComponent::GetFP() const
{
	return (HealthSet ? HealthSet->GetFP() : 0.0f);
}

// 26.12.11 추가 - FP 최대치
float ULeeHealthComponent::GetMaxFP() const
{
	return (HealthSet ? HealthSet->GetMaxFP() : 0.0f);
}

// 26.12.11 추가 - FP 변경을 HUD에 알리고, 필드에서만 저장 캐시에 기록한다 (보스전 값은 필드 진행에 섞지 않는다)
void ULeeHealthComponent::HandleFPChanged(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	OnFPChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);

	if (ULeeSaveSubsystem* FieldSaveSubsystem = GetFieldSaveSubsystem())
	{
		FieldSaveSubsystem->UpdateFP(NewValue);
	}
}

// 26.12.11 추가 - 필드(보스전이 아님)에서 로컬 플레이어가 조종하는 서버 Pawn일 때만 세이브 Subsystem을 돌려준다
ULeeSaveSubsystem* ULeeHealthComponent::GetFieldSaveSubsystem() const
{
	if (ULeeBossPartySubsystem::IsBossMultiplayer(this))
	{
		return nullptr;
	}
	return GetSaveSubsystemForLocalPlayer();
}

// 서버(Standalone/Listen 호스트)에서 로컬 플레이어가 조종하는 Pawn일 때만 세이브 Subsystem을 돌려준다
ULeeSaveSubsystem* ULeeHealthComponent::GetSaveSubsystemForLocalPlayer() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->HasAuthority() || !Pawn->IsPlayerControlled() || !Pawn->IsLocallyControlled())
	{
		return nullptr;
	}

	const UGameInstance* GameInstance = Pawn->GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<ULeeSaveSubsystem>() : nullptr;
}


void ULeeHealthComponent::HandleHealthChanged(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	OnHealthChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);
}

void ULeeHealthComponent::HandleMaxHealthChanged(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	OnMaxHealthChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);
}

void ULeeHealthComponent::HandleStaminaChanged(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	OnStaminaChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);
}

void ULeeHealthComponent::HandleMaxStaminaChanged(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	OnMaxStaminaChanged.Broadcast(this, OldValue, NewValue, DamageInstigator);
}

void ULeeHealthComponent::HandleOutOfHealth(AActor* DamageInstigator, AActor* DamageCauser,
	const FGameplayEffectSpec* DamageEffectSpec, float DamageMagnitude, float OldValue, float NewValue)
{
	
#if WITH_SERVER_CODE
	if (AbilitySystemComponent && DamageEffectSpec)
	{
		// 26.11.02 추가 - 보스전에서 서 있는 동료가 있으면 사망 대신 넉다운 (이미 넉다운이면 사망)
		if (TryEnterDowned(DamageInstigator))
		{
			return;
		}

		// Send the "GameplayEvent.Death" gameplay event through the owner's ability system.  This can be used to trigger a death gameplay ability.
		{
			FGameplayEventData Payload;
			Payload.EventTag = MyTags::Souls::GameplayEvent_Death;
			Payload.Instigator = DamageInstigator;
			Payload.Target = AbilitySystemComponent->GetAvatarActor();
			Payload.OptionalObject = DamageEffectSpec->Def;
			Payload.ContextHandle = DamageEffectSpec->GetEffectContext();
			Payload.InstigatorTags = *DamageEffectSpec->CapturedSourceTags.GetAggregatedTags();
			Payload.TargetTags = *DamageEffectSpec->CapturedTargetTags.GetAggregatedTags();
			Payload.EventMagnitude = DamageMagnitude;

			// 26.10.29 추가 - 사망 몽타주를 서버에서 한 번만 골라 실어 보낸다.
			// Death 어빌리티(ServerInitiated)는 서버와 소유 클라이언트에서 각각 실행되는데,
			// 각자 랜덤으로 고르면 서로 다른 몽타주가 재생되므로 이벤트 데이터로 통일한다.
			if (const ALeeCharacter* LeeCharacter = Cast<ALeeCharacter>(AbilitySystemComponent->GetAvatarActor()))
			{
				Payload.OptionalObject2 = LeeCharacter->GetRandomDeathMontage();
			}

			FScopedPredictionWindow NewScopedWindow(AbilitySystemComponent, true);
			const int32 ActivatedCount = AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);

			// 26.11.26 추가 - [진단] 사망 이벤트로 Death 어빌리티가 실제로 켜졌는지 (0이면 사망 몽타주·공격 취소가 일어나지 않음)
			UE_LOG(LogLee, Log, TEXT("[DeathDiag] %s 사망 이벤트 → 활성화된 어빌리티 %d개, 몽타주=%s"),
				*GetNameSafe(AbilitySystemComponent->GetAvatarActor()), ActivatedCount, *GetNameSafe(Payload.OptionalObject2));
		}

		// Send a standardized verb message that other systems can observe
		{
			FLeeVerbMessage Message;
			Message.Verb = MyTags::Lyra::Lyra_Elimination_Message;
			Message.Instigator = DamageInstigator;
			Message.InstigatorTags = *DamageEffectSpec->CapturedSourceTags.GetAggregatedTags();
			Message.Target = ULeeVerbMessageHelpers::GetPlayerStateFromObject(AbilitySystemComponent->GetAvatarActor());
			Message.TargetTags = *DamageEffectSpec->CapturedTargetTags.GetAggregatedTags();
			//@TODO: Fill out context tags, and any non-ability-system source/instigator tags
			//@TODO: Determine if it's an opposing team kill, self-own, team kill, etc...

			UGameplayMessageSubsystem& MessageSystem = UGameplayMessageSubsystem::Get(GetWorld());
			MessageSystem.BroadcastMessage(Message.Verb, Message);
		}

		//@TODO: assist messages (could compute from damage dealt elsewhere)?
	}

#endif // #if WITH_SERVER_CODE
}


// 넉다운 가능 판정은 보스 파티 Subsystem에 맡기고, 가능하면 GA_Downed를 트리거하는 이벤트를 보낸다
bool ULeeHealthComponent::TryEnterDowned(AActor* DamageInstigator)
{
	if (!AbilitySystemComponent || AbilitySystemComponent->HasMatchingGameplayTag(MyTags::Souls::Status_Downed))
	{
		return false;
	}

	const ULeeBossPartySubsystem* BossPartySubsystem = GetWorld()->GetSubsystem<ULeeBossPartySubsystem>();
	if (!BossPartySubsystem || !BossPartySubsystem->CanEnterDowned(Cast<APawn>(GetOwner())))
	{
		return false;
	}

	FGameplayEventData Payload;
	Payload.EventTag = MyTags::Souls::GameplayEvent_Downed;
	Payload.Instigator = DamageInstigator;
	Payload.Target = AbilitySystemComponent->GetAvatarActor();

	FScopedPredictionWindow NewScopedWindow(AbilitySystemComponent, true);
	AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);
	return true;
}

// 데미지 Spec 없이 Death 어빌리티를 트리거한다 (사망 몽타주는 HandleOutOfHealth와 같이 서버에서 골라 싣는다)
void ULeeHealthComponent::TriggerDeathWithoutDamage()
{
	if (!AbilitySystemComponent || DeathState != ELeeDeathState::NotDead || !GetOwner()->HasAuthority())
	{
		return;
	}

	FGameplayEventData Payload;
	Payload.EventTag = MyTags::Souls::GameplayEvent_Death;
	Payload.Target = AbilitySystemComponent->GetAvatarActor();
	if (const ALeeCharacter* LeeCharacter = Cast<ALeeCharacter>(AbilitySystemComponent->GetAvatarActor()))
	{
		Payload.OptionalObject2 = LeeCharacter->GetRandomDeathMontage();
	}

	FScopedPredictionWindow NewScopedWindow(AbilitySystemComponent, true);
	AbilitySystemComponent->HandleGameplayEvent(Payload.EventTag, &Payload);
}

// Health를 바로 덮어쓴다. GE를 거치지 않으므로 OutOfHealth 플래그와 서버 HUD 이벤트를 직접 맞춰 준다
void ULeeHealthComponent::SetHealthDirect(float NewHealth)
{
	if (!AbilitySystemComponent || !HealthSet || !GetOwner()->HasAuthority())
	{
		return;
	}

	const float OldHealth = HealthSet->GetHealth();
	AbilitySystemComponent->ApplyModToAttribute(ULeeSoulsStatSet::GetHealthAttribute(), EGameplayModOp::Override, NewHealth);

	// 다음 피격으로 다시 0이 되면 OnOutOfHealth가 불리도록 플래그를 현재 값에 맞춘다
	const_cast<ULeeSoulsStatSet*>(HealthSet.Get())->bOutOfHealth = (HealthSet->GetHealth() <= 0.0f);

	// 서버(호스트) HUD 갱신용 — 클라이언트는 OnRep_Health에서 같은 이벤트를 받는다
	HealthSet->OnHealthChanged.Broadcast(nullptr, nullptr, nullptr, HealthSet->GetHealth() - OldHealth, OldHealth, HealthSet->GetHealth());
}

void ULeeHealthComponent::StartDeath()
{
	if (DeathState != ELeeDeathState::NotDead)
	{
		return;
	}

	DeathState = ELeeDeathState::DeathStarted;

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(MyTags::Souls::Status_Death_Dying, 1);
	}

	AActor* Owner = GetOwner();
	check(Owner);

	OnDeathStarted.Broadcast(Owner);

	Owner->ForceNetUpdate();

	// 26.11.02 추가 - 보스전이면 관전 시작 / 전멸 판정 (서버)
	if (Owner->HasAuthority())
	{
		if (ULeeBossPartySubsystem* BossPartySubsystem = GetWorld()->GetSubsystem<ULeeBossPartySubsystem>())
		{
			BossPartySubsystem->HandlePlayerDeathStarted(Cast<APawn>(Owner));
			// 26.11.02 추가 - 보스(Actor Tag "Boss") 처치 판정
			BossPartySubsystem->HandleBossDeathStarted(Owner);
		}
	}
}


void ULeeHealthComponent::FinishDeath()
{
	if (DeathState != ELeeDeathState::DeathStarted)
	{
		return;
	}

	DeathState = ELeeDeathState::DeathFinished;

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(MyTags::Souls::Status_Death_Dead, 1);
	}

	AActor* Owner = GetOwner();
	check(Owner);

	OnDeathFinished.Broadcast(Owner);

	Owner->ForceNetUpdate();
}


void ULeeHealthComponent::DamageSelfDestruct(bool bFellOutOfWorld)
{
	if ((DeathState == ELeeDeathState::NotDead) && AbilitySystemComponent)
	{
		const TSubclassOf<UGameplayEffect> DamageGE = ULeeAssetManager::GetSubclass(ULeeGameData::Get().DamageGameplayEffect_SetByCaller);

		if (!DamageGE)
		{
			UE_LOG(LogLee, Error, TEXT("LyraHealthComponent: DamageSelfDestruct failed for owner [%s]. Unable to find gameplay effect [%s]."), *GetNameSafe(GetOwner()), *ULeeGameData::Get().DamageGameplayEffect_SetByCaller.GetAssetName());
			return;
		}

		FGameplayEffectSpecHandle SpecHandle = AbilitySystemComponent->MakeOutgoingSpec(DamageGE, 1.f, AbilitySystemComponent->MakeEffectContext());
		FGameplayEffectSpec* Spec = SpecHandle.Data.Get();

		if (!Spec)
		{
			UE_LOG(LogLee, Error, TEXT("LyraHealthComponent: DamageSelfDestruct failed for owner [%s]. Unable to make outgoing spec for [%s]."), *GetNameSafe(GetOwner()), *GetNameSafe(DamageGE));
			return;
		}

		Spec->AddDynamicAssetTag(MyTags::Souls::Gameplay_DamageSelfDestruct);

		if (bFellOutOfWorld)
		{
			Spec->AddDynamicAssetTag(MyTags::Souls::Gameplay_FellOutOfWorld);
		}
		const float DamageAmount = -GetMaxHealth();

		Spec->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Damage, DamageAmount);
		AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*Spec);
	}
}


void ULeeHealthComponent::UninitializeAbilitySystem()
{
	AbilitySystemComponent = nullptr;
	HealthSet = nullptr;
}

static AActor* GetInstigatorFromAttributeChangeData(const FOnAttributeChangeData& ChangeData)
{
	if (ChangeData.GEModData != nullptr)
	{
		const FGameplayEffectContextHandle& EffectContextHandle = ChangeData.GEModData->EffectSpec.GetEffectContext();
		return EffectContextHandle.GetOriginalInstigator();
	}
	return nullptr;
}


// ULeeHealthComponent* ULeeHealthComponent::FindHealthComponent(const AActor* Actor)
// {
// 	if (!Actor)
// 	{
// 		return nullptr;
// 	}
// 	ULeeHealthComponent* HealthComponent = Actor->FindComponentByClass<ULeeHealthComponent>();
// 	return HealthComponent;
// }




void ULeeHealthComponent::HandleHealthChanged(const FOnAttributeChangeData& ChangeData)
{
	OnHealthChanged.Broadcast(this,ChangeData.OldValue, ChangeData.NewValue, GetInstigatorFromAttributeChangeData(ChangeData));

	// HP가 10% 이하로 떨어지면 처형 가능 상태 부여
	if (ChangeData.NewValue > 0.0f && GetMaxHealth() > 0.0f)
	{
		if ((ChangeData.NewValue / GetMaxHealth()) <= 0.1f)
		{
			if (AbilitySystemComponent && !AbilitySystemComponent->HasMatchingGameplayTag(MyTags::Souls::Status_Vulnerable_Execution))
			{
				AbilitySystemComponent->AddLooseGameplayTag(MyTags::Souls::Status_Vulnerable_Execution);
			}
		}
	}
}




//
// void ULeeHealthComponent::InitializeAbilitySystem(class ULeeAbilitySystemComponent* InASC)
// {
// 	AActor* Owner = GetOwner();
// 	check(Owner);
//
// 	if (AbilitySystemComponent)
// 	{
// 		UE_LOG(LogLee, Error, TEXT("HakHealthComponent: Health component for owner [%s] has already been initialized with an ability system."), *GetNameSafe(Owner));
// 		return ;
// 	}
//
// 	AbilitySystemComponent = InASC;
// 	if (!AbilitySystemComponent)
// 	{
// 		return;
// 	}
//
// 	HealthSet = AbilitySystemComponent->GetSet<ULeeHealthSet>();
// 	if (!HealthSet)
// 	{
// 		return;
// 	}
//
// 	AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(ULeeHealthSet::GetHealthAttribute()).AddUObject(this, &ThisClass::HandleHealthChanged);
//
// 	OnHealthChanged.Broadcast(this, HealthSet->GetHealth(), HealthSet->GetHealth(), nullptr);
// }
