// Fill out your copyright notice in the Description page of Project Settings.


#include "LeeAbilityCost_FP.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "LeeGameplayAbility.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"

// 현재 FP가 Cost 이상인지 확인한다. 비용 GE가 비어 있으면 설정 오류로 보고 발동을 막는다
bool ULeeAbilityCost_FP::CheckCost(const ULeeGameplayAbility* Ability, const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!CostEffect)
	{
		UE_LOG(LogLee, Warning, TEXT("[Skill] %s: FP 비용의 CostEffect가 비어 있어 발동하지 않음"), *GetNameSafe(Ability));
		return false;
	}

	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (!ASC)
	{
		return false;
	}

	return ASC->GetNumericAttribute(ULeeSoulsStatSet::GetFPAttribute()) >= Cost;
}

// 서버에서만 FP를 Cost만큼 뺀다 (클라이언트는 복제된 값으로 갱신된다)
void ULeeAbilityCost_FP::ApplyCost(const ULeeGameplayAbility* Ability, const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo)
{
	if (!CostEffect || !ActorInfo || !ActorInfo->IsNetAuthority())
	{
		return;
	}

	UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get();
	if (!ASC)
	{
		return;
	}

	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(Ability);
	const FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(CostEffect, 1.0f, Context);
	if (!SpecHandle.IsValid())
	{
		UE_LOG(LogLee, Warning, TEXT("[Skill] %s: FP 비용 GE 스펙을 만들지 못함"), *GetNameSafe(Ability));
		return;
	}

	SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_FP, -Cost);
	ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
	UE_LOG(LogLee, Log, TEXT("[Skill] %s: FP -%.0f"), *GetNameSafe(Ability), Cost);
}
