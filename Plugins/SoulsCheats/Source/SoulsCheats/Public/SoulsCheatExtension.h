#pragma once

#include "CoreMinimal.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayEffectTypes.h"
#include "GameFramework/CheatManager.h"
#include "SoulsCheatExtension.generated.h"

class UAbilitySystemComponent;
class UGameplayEffect;
struct FGameplayAttribute;

// 26.12.11 추가 - 게임플레이 시험용 콘솔 치트 모음 (FP·스태미나·HP·에스트·무적·상태 출력).
// 게임 모듈에 의존하지 않도록 어트리뷰트는 이름으로, 태그는 문자열로 찾는다.
// 값은 런타임에 만든 즉시 GE로 바꿔 어트리뷰트 셋의 최대치 제한·HUD 갱신·저장이 그대로 동작한다. 싱글·리슨 호스트(서버)에서만 동작한다.
UCLASS()
class USoulsCheatExtension : public UCheatManagerExtension
{
	GENERATED_BODY()

public:
	// ===== FP =====
	/** FP에 Amount만큼 더한다 (음수면 뺀다). 10 = 구슬 1칸 */
	UFUNCTION(Exec)
	void AddFP(float Amount);

	/** FP를 Value로 설정한다 */
	UFUNCTION(Exec)
	void SetFP(float Value);

	/** FP를 최대치로 채운다 */
	UFUNCTION(Exec)
	void FullFP();

	/** FP 무한 켜기/끄기 (스킬을 써도 최대치 유지) */
	UFUNCTION(Exec)
	void InfiniteFP();

	// ===== 스태미나 =====
	/** 스태미나에 Amount만큼 더한다 (음수면 뺀다) */
	UFUNCTION(Exec)
	void AddStamina(float Amount);

	/** 스태미나를 Value로 설정한다 (0이면 그로기가 걸릴 수 있다) */
	UFUNCTION(Exec)
	void SetStamina(float Value);

	/** 스태미나를 최대치로 채운다 */
	UFUNCTION(Exec)
	void FullStamina();

	/** 스태미나 무한 켜기/끄기 (써도 최대치 유지, 스태미나 0 그로기 없음) */
	UFUNCTION(Exec)
	void InfiniteStamina();

	// ===== HP·에스트 =====
	/** HP를 Value로 설정한다 (0이면 사망 처리) */
	UFUNCTION(Exec)
	void SetHP(float Value);

	/** HP를 최대치로 채운다 */
	UFUNCTION(Exec)
	void FullHP();

	/** 에스트 횟수를 최대치로 채운다 */
	UFUNCTION(Exec)
	void FullEstus();

	// ===== 생존 =====
	/** 무적 켜기/끄기 (Souls.Status.Invincible 태그. 엔진에 God 명령이 이미 있어 이름을 달리했다) */
	UFUNCTION(Exec)
	void Invincible();

	// ===== 정보 =====
	/** 내 어트리뷰트 전체(현재값/기본값), 치트 켜짐 상태, 보유 태그를 출력한다 */
	UFUNCTION(Exec)
	void StatusPrint();

	/** 치트 목록과 사용법을 출력한다 */
	UFUNCTION(Exec)
	void CheatHelp();

private:
	/** 조종 중인 Pawn의 ASC. 서버가 아니거나 Pawn이 없으면 이유를 출력하고 nullptr */
	UAbilitySystemComponent* GetMyASC() const;

	/** ASC에 붙은 어트리뷰트 셋들에서 이름이 같은 어트리뷰트를 찾는다 */
	static bool FindAttribute(const UAbilitySystemComponent* ASC, FName AttributeName, FGameplayAttribute& OutAttribute);

	/** 즉시 GE 하나로 어트리뷰트 기본값을 바꾼다 (Op = AddBase 또는 Override). 바꿨으면 true */
	bool ApplyInstant(UAbilitySystemComponent* ASC, FName AttributeName, EGameplayModOp::Type Op, float Value);

	/** 어트리뷰트를 같은 셋의 최대치 어트리뷰트 값으로 채운다 */
	bool FillToMax(UAbilitySystemComponent* ASC, FName AttributeName, FName MaxAttributeName);

	/** 무한 고정 켜기/끄기 — 현재값을 최대치로 덮는(Override) 무한 GE를 붙이거나 뗀다 */
	void ToggleLock(FName AttributeName, FName MaxAttributeName, FActiveGameplayEffectHandle& LockHandle, const TCHAR* Label);

	/** 화면 콘솔과 출력 로그에 함께 출력한다 */
	void Print(const FString& Message) const;

	/** 무한 FP 고정 GE 핸들 (유효하면 켜짐) */
	FActiveGameplayEffectHandle InfiniteFPHandle;

	/** 무한 스태미나 고정 GE 핸들 (유효하면 켜짐) */
	FActiveGameplayEffectHandle InfiniteStaminaHandle;

	/** 무적 켜짐 여부 (이 치트가 붙인 무적 태그) */
	bool bInvincible = false;
};
