#include "SoulsCheatExtension.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AttributeSet.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoulsCheats, Log, All);

namespace SoulsCheats
{
	// 게임 모듈(ULeeSoulsStatSet)의 어트리뷰트 이름 — 이름으로 찾으므로 게임 모듈을 참조하지 않는다
	static const FName FP(TEXT("FP"));
	static const FName MaxFP(TEXT("MaxFP"));
	static const FName Stamina(TEXT("Stamina"));
	static const FName MaxStamina(TEXT("MaxStamina"));
	static const FName Health(TEXT("Health"));
	static const FName MaxHealth(TEXT("MaxHealth"));
	static const FName EstusCharges(TEXT("EstusCharges"));
	static const FName MaxEstusCharges(TEXT("MaxEstusCharges"));

	// 무적 태그 — 게임의 ULeeSoulsStatSet::PreGameplayEffectExecute가 이 태그가 있으면 HP 감소를 막는다
	static const FName InvincibleTag(TEXT("Souls.Status.Invincible"));
}

// ===== FP =====

// FP에 Amount만큼 더한다 (0 ~ MaxFP 제한은 어트리뷰트 셋이 한다)
void USoulsCheatExtension::AddFP(float Amount)
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (ApplyInstant(ASC, SoulsCheats::FP, EGameplayModOp::AddBase, Amount))
		{
			FGameplayAttribute Attribute;
			FindAttribute(ASC, SoulsCheats::FP, Attribute);
			Print(FString::Printf(TEXT("FP %+.0f → %.0f"), Amount, ASC->GetNumericAttribute(Attribute)));
		}
	}
}

// FP를 Value로 설정한다
void USoulsCheatExtension::SetFP(float Value)
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (ApplyInstant(ASC, SoulsCheats::FP, EGameplayModOp::Override, Value))
		{
			FGameplayAttribute Attribute;
			FindAttribute(ASC, SoulsCheats::FP, Attribute);
			Print(FString::Printf(TEXT("FP = %.0f"), ASC->GetNumericAttribute(Attribute)));
		}
	}
}

// FP를 최대치로 채운다
void USoulsCheatExtension::FullFP()
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (FillToMax(ASC, SoulsCheats::FP, SoulsCheats::MaxFP))
		{
			Print(TEXT("FP 가득"));
		}
	}
}

// FP 무한 켜기/끄기
void USoulsCheatExtension::InfiniteFP()
{
	ToggleLock(SoulsCheats::FP, SoulsCheats::MaxFP, InfiniteFPHandle, TEXT("FP"));
}

// ===== 스태미나 =====

// 스태미나에 Amount만큼 더한다
void USoulsCheatExtension::AddStamina(float Amount)
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (ApplyInstant(ASC, SoulsCheats::Stamina, EGameplayModOp::AddBase, Amount))
		{
			FGameplayAttribute Attribute;
			FindAttribute(ASC, SoulsCheats::Stamina, Attribute);
			Print(FString::Printf(TEXT("스태미나 %+.0f → %.0f"), Amount, ASC->GetNumericAttribute(Attribute)));
		}
	}
}

// 스태미나를 Value로 설정한다
void USoulsCheatExtension::SetStamina(float Value)
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (ApplyInstant(ASC, SoulsCheats::Stamina, EGameplayModOp::Override, Value))
		{
			FGameplayAttribute Attribute;
			FindAttribute(ASC, SoulsCheats::Stamina, Attribute);
			Print(FString::Printf(TEXT("스태미나 = %.0f"), ASC->GetNumericAttribute(Attribute)));
		}
	}
}

// 스태미나를 최대치로 채운다
void USoulsCheatExtension::FullStamina()
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (FillToMax(ASC, SoulsCheats::Stamina, SoulsCheats::MaxStamina))
		{
			Print(TEXT("스태미나 가득"));
		}
	}
}

// 스태미나 무한 켜기/끄기
void USoulsCheatExtension::InfiniteStamina()
{
	ToggleLock(SoulsCheats::Stamina, SoulsCheats::MaxStamina, InfiniteStaminaHandle, TEXT("스태미나"));
}

// ===== HP·에스트 =====

// HP를 Value로 설정한다 (0이면 어트리뷰트 셋이 사망 처리를 시작한다)
void USoulsCheatExtension::SetHP(float Value)
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (ApplyInstant(ASC, SoulsCheats::Health, EGameplayModOp::Override, Value))
		{
			FGameplayAttribute Attribute;
			FindAttribute(ASC, SoulsCheats::Health, Attribute);
			Print(FString::Printf(TEXT("HP = %.0f"), ASC->GetNumericAttribute(Attribute)));
		}
	}
}

// HP를 최대치로 채운다
void USoulsCheatExtension::FullHP()
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (FillToMax(ASC, SoulsCheats::Health, SoulsCheats::MaxHealth))
		{
			Print(TEXT("HP 가득"));
		}
	}
}

// 에스트 횟수를 최대치로 채운다 (HUD 포션 숫자·필드 저장도 갱신된다)
void USoulsCheatExtension::FullEstus()
{
	if (UAbilitySystemComponent* ASC = GetMyASC())
	{
		if (FillToMax(ASC, SoulsCheats::EstusCharges, SoulsCheats::MaxEstusCharges))
		{
			Print(TEXT("에스트 가득"));
		}
	}
}

// ===== 생존 =====

// 무적 켜기/끄기 — 무적 태그를 느슨한 태그로 붙이거나 뗀다 (구르기 중 가드 불가 공격은 게임 규칙상 무적을 뚫는다)
void USoulsCheatExtension::Invincible()
{
	UAbilitySystemComponent* ASC = GetMyASC();
	if (!ASC)
	{
		return;
	}

	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(SoulsCheats::InvincibleTag, /*ErrorIfNotFound*/false);
	if (!Tag.IsValid())
	{
		Print(FString::Printf(TEXT("무적 태그 %s를 찾지 못했습니다"), *SoulsCheats::InvincibleTag.ToString()));
		return;
	}

	if (bInvincible)
	{
		// 다른 효과(처형 무적 등)가 붙인 태그는 남기고, 이 치트가 붙인 1개만 뗀다
		if (ASC->HasMatchingGameplayTag(Tag))
		{
			ASC->RemoveLooseGameplayTag(Tag);
		}
		bInvincible = false;
		Print(TEXT("무적 끔"));
	}
	else
	{
		ASC->AddLooseGameplayTag(Tag);
		bInvincible = true;
		Print(TEXT("무적 켬 (HP가 줄지 않음. 단 구르기 중 가드 불가 공격은 관통)"));
	}
}

// ===== 정보 =====

// 내 어트리뷰트 전체(현재값/기본값), 치트 켜짐 상태, 보유 태그를 출력한다
void USoulsCheatExtension::StatusPrint()
{
	UAbilitySystemComponent* ASC = GetMyASC();
	if (!ASC)
	{
		return;
	}

	Print(FString::Printf(TEXT("===== 상태: %s ====="), *GetNameSafe(ASC->GetAvatarActor())));
	for (const UAttributeSet* Set : ASC->GetSpawnedAttributes())
	{
		if (!Set)
		{
			continue;
		}
		for (TFieldIterator<FProperty> It(Set->GetClass()); It; ++It)
		{
			if (!FGameplayAttribute::IsGameplayAttributeDataProperty(*It))
			{
				continue;
			}
			const FGameplayAttribute Attribute(*It);
			Print(FString::Printf(TEXT("  %s.%s = %.1f (기본 %.1f)"), *Set->GetClass()->GetName(), *It->GetName(),
				ASC->GetNumericAttribute(Attribute), ASC->GetNumericAttributeBase(Attribute)));
		}
	}

	Print(FString::Printf(TEXT("  무한 FP: %s / 무한 스태미나: %s / 무적: %s"),
		(InfiniteFPHandle.IsValid() && ASC->GetActiveGameplayEffect(InfiniteFPHandle)) ? TEXT("켜짐") : TEXT("꺼짐"),
		(InfiniteStaminaHandle.IsValid() && ASC->GetActiveGameplayEffect(InfiniteStaminaHandle)) ? TEXT("켜짐") : TEXT("꺼짐"),
		bInvincible ? TEXT("켜짐") : TEXT("꺼짐")));

	FGameplayTagContainer OwnedTags;
	ASC->GetOwnedGameplayTags(OwnedTags);
	Print(FString::Printf(TEXT("  보유 태그: %s"), *OwnedTags.ToStringSimple()));
}

// 치트 목록과 사용법을 출력한다
void USoulsCheatExtension::CheatHelp()
{
	Print(TEXT("===== Souls 치트 (싱글·호스트 전용, 10점 = FP 구슬 1칸) ====="));
	Print(TEXT("  AddFP <양> / SetFP <값> / FullFP / InfiniteFP(켜기·끄기)"));
	Print(TEXT("  AddStamina <양> / SetStamina <값> / FullStamina / InfiniteStamina(켜기·끄기)"));
	Print(TEXT("  SetHP <값>(0이면 사망) / FullHP / FullEstus"));
	Print(TEXT("  Invincible(켜기·끄기, 엔진 God과 별개)"));
	Print(TEXT("  StatusPrint(어트리뷰트·태그·치트 상태 출력) / CheatHelp"));
}

// ===== 내부 =====

// 조종 중인 Pawn의 ASC. 값은 서버에서만 바꿀 수 있으므로 게스트 화면이면 안내만 출력한다
UAbilitySystemComponent* USoulsCheatExtension::GetMyASC() const
{
	APlayerController* PC = GetPlayerController();
	if (!PC)
	{
		return nullptr;
	}

	if (!PC->HasAuthority())
	{
		Print(TEXT("Souls 치트는 서버(싱글·리슨 호스트)에서만 동작합니다. 2인 시험은 호스트 화면에서 쓰세요."));
		return nullptr;
	}

	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->GetPawn());
	if (!ASC)
	{
		ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC->PlayerState);
	}
	if (!ASC)
	{
		Print(TEXT("조종 중인 캐릭터의 ASC를 찾지 못했습니다 (스폰 전이면 잠시 뒤 다시 입력하세요)"));
	}
	return ASC;
}

// ASC에 붙은 어트리뷰트 셋들에서 이름이 같은 어트리뷰트를 찾는다
bool USoulsCheatExtension::FindAttribute(const UAbilitySystemComponent* ASC, FName AttributeName, FGameplayAttribute& OutAttribute)
{
	if (!ASC)
	{
		return false;
	}

	for (const UAttributeSet* Set : ASC->GetSpawnedAttributes())
	{
		if (!Set)
		{
			continue;
		}
		for (TFieldIterator<FProperty> It(Set->GetClass()); It; ++It)
		{
			if (It->GetFName() == AttributeName && FGameplayAttribute::IsGameplayAttributeDataProperty(*It))
			{
				OutAttribute = FGameplayAttribute(*It);
				return true;
			}
		}
	}
	return false;
}

// 런타임에 만든 즉시 GE로 기본값을 바꾼다. GE 실행 경로를 지나므로 어트리뷰트 셋의 최대치 제한·변경 알림(HUD·저장)이 그대로 동작한다
bool USoulsCheatExtension::ApplyInstant(UAbilitySystemComponent* ASC, FName AttributeName, EGameplayModOp::Type Op, float Value)
{
	FGameplayAttribute Attribute;
	if (!FindAttribute(ASC, AttributeName, Attribute))
	{
		Print(FString::Printf(TEXT("어트리뷰트 %s를 찾지 못했습니다"), *AttributeName.ToString()));
		return false;
	}

	UGameplayEffect* Effect = NewObject<UGameplayEffect>(GetTransientPackage(), NAME_None, RF_Transient);
	Effect->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
	Modifier.Attribute = Attribute;
	Modifier.ModifierOp = Op;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Value));

	ASC->ApplyGameplayEffectToSelf(Effect, 1.0f, ASC->MakeEffectContext());
	return true;
}

// 어트리뷰트를 최대치 어트리뷰트의 현재값으로 채운다
bool USoulsCheatExtension::FillToMax(UAbilitySystemComponent* ASC, FName AttributeName, FName MaxAttributeName)
{
	FGameplayAttribute MaxAttribute;
	if (!FindAttribute(ASC, MaxAttributeName, MaxAttribute))
	{
		Print(FString::Printf(TEXT("어트리뷰트 %s를 찾지 못했습니다"), *MaxAttributeName.ToString()));
		return false;
	}
	return ApplyInstant(ASC, AttributeName, EGameplayModOp::Override, ASC->GetNumericAttribute(MaxAttribute));
}

// 무한 고정 켜기/끄기. 켤 때는 먼저 최대치로 채워 HUD를 맞춘 뒤, 현재값을 최대치로 덮는 무한 GE를 붙인다.
// 비용·피해는 기본값만 줄이고 현재값은 계속 최대치라, 스킬 발동 검사와 스태미나 0 그로기 판정이 항상 최대치를 본다
void USoulsCheatExtension::ToggleLock(FName AttributeName, FName MaxAttributeName, FActiveGameplayEffectHandle& LockHandle, const TCHAR* Label)
{
	UAbilitySystemComponent* ASC = GetMyASC();
	if (!ASC)
	{
		return;
	}

	// 켜져 있으면 끈다 (끈 뒤 줄어 있던 기본값이 드러나지 않게 최대치로 채운다)
	if (LockHandle.IsValid() && ASC->GetActiveGameplayEffect(LockHandle))
	{
		ASC->RemoveActiveGameplayEffect(LockHandle);
		LockHandle.Invalidate();
		FillToMax(ASC, AttributeName, MaxAttributeName);
		Print(FString::Printf(TEXT("%s 무한 끔 (최대치로 채움)"), Label));
		return;
	}
	LockHandle.Invalidate();

	FGameplayAttribute Attribute;
	FGameplayAttribute MaxAttribute;
	if (!FindAttribute(ASC, AttributeName, Attribute) || !FindAttribute(ASC, MaxAttributeName, MaxAttribute))
	{
		Print(FString::Printf(TEXT("어트리뷰트 %s 또는 %s를 찾지 못했습니다"), *AttributeName.ToString(), *MaxAttributeName.ToString()));
		return;
	}

	const float MaxValue = ASC->GetNumericAttribute(MaxAttribute);
	FillToMax(ASC, AttributeName, MaxAttributeName);

	UGameplayEffect* Effect = NewObject<UGameplayEffect>(GetTransientPackage(), NAME_None, RF_Transient);
	Effect->DurationPolicy = EGameplayEffectDurationType::Infinite;
	FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
	Modifier.Attribute = Attribute;
	Modifier.ModifierOp = EGameplayModOp::Override;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(MaxValue));

	LockHandle = ASC->ApplyGameplayEffectToSelf(Effect, 1.0f, ASC->MakeEffectContext());
	Print(FString::Printf(TEXT("%s 무한 켬 (%.0f 유지)"), Label, MaxValue));
}

// 화면 콘솔과 출력 로그에 함께 출력한다
void USoulsCheatExtension::Print(const FString& Message) const
{
	UE_LOG(LogSoulsCheats, Display, TEXT("%s"), *Message);
	if (APlayerController* PC = GetPlayerController())
	{
		PC->ClientMessage(Message);
	}
}
