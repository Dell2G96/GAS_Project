#pragma once
 
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "LeeDefenseComponent.generated.h"

class UAbilitySystemComponent;
class UGameplayEffect;

/**
 * 플레이어/Enemy 공통 방어 후처리 컴포넌트 (서버 전용 로직).
 * LeeCharacter 계열 BP(Player, Enemy)에 공통으로 부착한다 (Q1: 공통 컴포넌트 방식 결정 반영).
 *
 * 역할:
 *  1) LeeSoulsStatSet::OnDamageResolved 수신 → 판정 결과 태그(Souls.DamageResult.*)별로
 *     GameplayEvent 발송 + 반대편 GE 적용 (ExecCalc는 계산만 하므로 여기서 부수효과 담당)
 *  2) LeeSoulsStatSet::OnOutOfStamina 수신 → 원인 태그로 GuardBreak/PostureBreak 분기 
 *     + GE_Groggy 적용 (Enemy는 기존 LeeFinisherTargetComponent와 중복 적용되지 않도록 태그 검사)
 *  3) 가드 수치(GuardStaminaCost/GuardValidAngleDeg) 보관 — ULeeExecCalc_Damage가 읽어간다
 */

UCLASS(Blueprintable, ClassGroup = (Lee), meta = (BlueprintSpawnableComponent))
class GAS_PROJECT_API ULeeDefenseComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULeeDefenseComponent();

	float GetGuardStaminaCost() const { return GuardStaminaCost; }
	float GetStaminaDamageOnParry() const { return StaminaDamageOnParry; }
	/** 가드 유효범위(half-angle, 정면 기준 좌우 각각 허용 각도)를 반환 */
	float GetGuardValidAngleDeg() const { return GuardValidAngleDeg; }

	/** 26.11.29 추가 - "패리 각도 없음" 값 (찌르기·투사체·칼끝 이동을 모르는 타격). 퍼펙트 가드 이벤트 EventMagnitude에 이 값이 오면 기본 섹션 */
	static constexpr float NoParryAngle = 1000.0f;

	/** 26.11.29 추가 - 실제 각도(-180~180)인지 */
	static bool HasParryAngle(float Angle) { return FMath::Abs(Angle) <= 180.0f; }

	/**
	 * 26.11.29 추가 - 칼끝 이동(월드 벡터)을 방어자 기준 "칼이 들어온 쪽" 각도(도)로 바꾼다.
	 * 0 = 오른쪽, 90 = 위, 180 = 왼쪽, -90 = 아래. 이동이 없거나 찌르기(앞뒤 이동이 더 큼)면 NoParryAngle
	 */
	static float ComputeParryAngle(const AActor* Defender, const FVector& SwingDelta);

	/**
	 * [서버] 그로기 진입의 유일한 입구 — GE_Groggy 적용 + PostureBreak 이벤트 발송.
	 * 단, 가드브레이크/패리당함 연출 중이면 즉시 진입하지 않고 예약만 해둔다
	 * (연출 몽타주가 끝난 뒤 NotifyReactionFinished()가 실제로 진입시킨다).
	 * 이미 그로기 상태면 아무것도 하지 않는다.
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|Defense")
	void EnterGroggy(AActor* Instigator);

	/**
	 * 26.11.29 추가 - [서버] 띄워졌다가 착지한 순간의 그로기 진입 (ULeeGameplayAbility_Airborne이 호출).
	 * EnterGroggy와 같지만 PostureBreak 이벤트에 "누운 채"를 실어 HitReaction이 누운 그로기 몽타주를 고르게 한다.
	 */
	void EnterGroggyFromLanding(AActor* Instigator);

	/** 26.11.29 추가 - 누운 상태(Status.Airborne.Down) 피격 데미지 배율 (ExecCalc가 읽음) */
	float GetDownDamageMultiplier() const { return DownDamageMultiplier; }

	/**
	 * [서버] 선행 리액션 연출(가드브레이크/패리당함) 시작을 알린다.
	 * 이 구간에 스태미나가 고갈돼도 그로기 진입은 연출이 끝날 때까지 보류된다.
	 * 패리 경로처럼 "스태미나 감소 GE가 동기적으로 그로기를 유발하는" 상황을 막기 위해,
	 * GE를 적용하기 전에 먼저 호출해야 한다.
	 */
	void BeginReaction();

	/** [서버] 선행 리액션 몽타주 종료 — 보류돼 있던 그로기가 있으면 지금 진입시킨다 */
	void NotifyReactionFinished(AActor* Instigator);

	/** [디버그] 가드 판정 삼각형 시각화용 틱 — bDrawGuardArcDebug가 true일 때만 활성 */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * 26.12.03 추가 - [서버] 투사체 퍼펙트 가드의 패링 쪽(1 = 오른쪽, -1 = 왼쪽)을 고른다.
	 * 직전 투사체 패링이 ProjectileParryChainWindow 안이면 반대쪽(좌우 번갈아), 아니면 들어온 쪽(IncomingSide)
	 */
	float PickProjectileParrySide(float IncomingSide);

private:
	/** 26.12.03 추가 - 이 시간(초) 안에 투사체를 다시 퍼펙트 가드하면 패링 방향을 좌우 번갈아 바꾼다 (연사·화살비 대응) */
	UPROPERTY(EditDefaultsOnly, Category = "Lee|Defense|Projectile", meta = (ClampMin = "0.0"))
	float ProjectileParryChainWindow = 1.5f;

	/** 26.12.03 추가 - 직전 투사체 패링 시각·쪽 */
	float LastProjectileParryTime = -100.0f;
	float LastProjectileParrySide = 0.0f;

	/** [디버그] 가드 상태일 때 Player를 꼭짓점으로 하는 전방 삼각형(GuardValidAngleDeg)을 월드에 그린다 */
	void DrawGuardArcDebug() const;


	/** 오너 ASC의 SoulsStatSet 델리게이트 바인딩 (ASC 초기화 순서 때문에 다음 틱에 시도) */
	void BindToStatSetDelegates();

	/** [서버] 데미지 판정 확정 수신 → 결과 태그별 이벤트 발송/GE 적용 */
	void HandleDamageResolved(AActor* EffectInstigator, AActor* EffectCauser,
		const struct FGameplayEffectSpec* EffectSpec, float EffectMagnitude, float OldValue, float NewValue);

	/** [서버] 스태미나 0 도달 → 원인 태그로 GuardBreak/PostureBreak 분기 + 그로기 적용 */
	void HandleOutOfStamina(AActor* EffectInstigator, AActor* EffectCauser,
		const struct FGameplayEffectSpec* EffectSpec, float EffectMagnitude, float OldValue, float NewValue);

	/** 26.11.29 추가 - [서버] 그로기 진입 본체. bLying = 누운 채 그로기 (PostureBreak 이벤트 EventMagnitude = 1) */
	void EnterGroggyInternal(AActor* Instigator, bool bLying);

	/**
	 * 26.11.29 추가 - [서버] 띄우기 관련 피격 처리. 처리했으면 true (호출한 쪽은 경직 처리를 하지 않고 끝낸다)
	 *  - 이미 떠 있음: 공중이면 AirHit 이벤트(살짝 다시 띄움), 누움·기상 중이면 데미지만
	 *  - 띄우기 공격: bCanBeLaunched이고 그로기·슈퍼아머가 아니면 Launch 이벤트
	 */
	bool HandleAirborneHit(UAbilitySystemComponent* OwnerASC, const FGameplayTagContainer& ResultTags, AActor* Attacker, bool bHeavyHit);

	/** 그로기 GE 적용 (이미 그로기면 중복 적용하지 않음 — FinisherTargetComponent와 공존 안전) */
	void ApplyGroggy();

	/** 26.11.13 - [서버] 그로기 동안 스태미나를 채우는 타이머 시작 (GroggyDuration에 맞춰 끝날 때 최대) */
	void StartGroggyStaminaRecover(float Duration);

	/** 26.11.13 - [서버] 타이머 콜백 — 경과 비율만큼 스태미나를 채우고, 그로기가 끝났으면 최대로 채운 뒤 정지 */
	void TickGroggyStaminaRecover();

	/** 26.11.13 - [서버] GroggyStaminaRecoverEffect로 스태미나를 Amount만큼 더한다 */
	void AddStamina(float Amount);

	/** 26.11.13 - 그로기 스태미나 회복 타이머 / 시작 시각 / 실제 그로기 시간 */
	FTimerHandle GroggyStaminaRecoverTimerHandle;
	float GroggyStartTime = 0.0f;
	float GroggyRecoverDuration = 0.0f;

	/**
	 * [서버] 가드 브레이크 처리 — 가드 어빌리티 강제 종료 + GuardBreak 이벤트 발송.
	 * 그로기는 여기서 걸지 않는다. 가드브레이크 몽타주가 끝난 뒤 NotifyReactionFinished()가 진입시킨다.
	 * "스태미나가 0으로 떨어지는 순간"(OnOutOfStamina)과 "이미 0인 채 가드 피격"(OnDamageResolved)
	 * 두 경로가 이 함수 하나로 수렴하며, bReactionInProgress로 이중 발송을 막는다.
	 */
	void BreakGuard(AActor* Attacker);

	/** [서버] 연출 어빌리티가 콜백을 주지 못한 경우의 안전장치 — 보류된 그로기를 강제로 진입시킨다 */
	void ForceEnterPendingGroggy();

	/** [서버] 선행 리액션(가드브레이크/패리당함) 몽타주 재생 중 여부. 이 구간에는 그로기 진입을 보류한다 */
	bool bReactionInProgress = false;

	/** [서버] 연출이 끝나면 그로기에 진입해야 하는지 (연출 중 스태미나가 고갈된 경우 세워짐) */
	bool bGroggyPending = false;

	/** [서버] 보류된 그로기를 넘겨줄 Instigator (몽타주 종료 시점까지 보관) */
	TWeakObjectPtr<AActor> PendingGroggyInstigator;

	/** [서버] 보류 그로기 안전장치 타이머 */
	FTimerHandle PendingGroggyTimeoutHandle;

	/** Exclusive 그룹(공격 등) 어빌리티 취소 — HitReaction이 활성화될 슬롯 확보  */
	static void CancelExclusiveAbilities(UAbilitySystemComponent* ASC);

	/** GameplayEvent 발송 헬퍼 (Instigator = 상대편 액터). 26.11.29 - Magnitude 추가 (PostureBreak의 누운 그로기 표시) */
	static void SendGameplayEventTo(AActor* TargetActor, const FGameplayTag& EventTag, AActor* InstigatorActor, float Magnitude = 0.0f);

	/** 26.11.03 - [서버] 원격 플레이어 오너면 같은 이벤트를 소유 클라이언트에도 보낸다 (가드 플린치/패리 몽타주를 클라 인스턴스가 직접 재생하도록) */
	// 26.11.29 수정 - Magnitude 추가 (퍼펙트 가드의 패리 각도를 서버와 같은 값으로 클라에 전달)
	void SendEventToOwningClient(const FGameplayTag& EventTag, AActor* InstigatorActor, float Magnitude = 0.0f);

	/** 26.11.03 - [클라이언트] 서버가 보낸 방어 이벤트를 로컬 오너에게 발송. 26.11.29 - Magnitude 추가 */
	UFUNCTION(Client, Reliable)
	void Client_SendDefenseEvent(FGameplayTag EventTag, AActor* InstigatorActor, float Magnitude);

	UAbilitySystemComponent* GetOwnerASC() const;

	/** 26.11.11 - 슈퍼아머 태그로 이번 경직을 무시하는지 (bHeavyHit = 강공격 피격) */
	static bool IsStaggerBlockedBySuperArmor(const UAbilitySystemComponent* ASC, bool bHeavyHit);

	/** 26.11.11 - [서버] 공용 피격 이펙트·사운드 큐(GameplayCue.Souls.Hit.Impact) 실행 */
	// 26.11.12 수정 - CueTag를 받아 퍼펙트 가드 피드백 Cue에도 같은 위치·방향 계산을 쓴다
	void ExecuteHitImpactCue(const struct FGameplayEffectSpec* EffectSpec, AActor* Attacker, FGameplayTag CueTag) const;

	// 26.11.12 추가 - 데미지 Spec의 히트스톱 값으로 공격자·피격자 히트스톱 (싱글 전용)
	void ApplyHitStop(const struct FGameplayEffectSpec* EffectSpec, AActor* Attacker) const;
	
	
	
protected:
	virtual void BeginPlay() override;

	/** 일반 가드 피격 1회당 방어자 스태미나 소모량 (ExecCalc가 읽음) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense", meta = (ClampMin = "0.0"))
	float GuardStaminaCost = 20.0f;

	/** 퍼펙트 가드(패리) 성공 시 공격자 스태미나 감소량 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense", meta = (ClampMin = "0.0"))
	float StaminaDamageOnParry = 30.0f;

	/** 26.11.26 추가 - 퍼펙트 가드 히트스톱(슬로우) 시간 배율. 공격의 히트스톱 시간에 곱하고, 연속 타격 감쇠는 적용하지 않는다 (싱글 전용) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense", meta = (ClampMin = "0.0"))
	float PerfectGuardHitStopScale = 1.5f;

	/**
	 * 가드 유효범위 — 정면(Forward) 기준 "좌우 각각" 몇 도까지 가드가 성립하는지(half-angle, 도).
	 * 예: 45로 설정하면 정면 기준 ±45도(총 90도) 범위 안에서 맞아야 가드 성립.
	 * 이 범위를 벗어나면(예: 완전 측면 90도, 후면 등) 가드 중이어도 일반 피격으로 처리된다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float GuardValidAngleDeg = 45.0f;

	/** [디버그] 가드 중 전방 삼각형을 화면에 그릴지 여부. BP에서 켜고 끈다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Debug")
	bool bDrawGuardArcDebug = false;

	/** [디버그] 가드 삼각형 변의 길이(cm) — Player(꼭짓점)에서 좌/우 끝점까지 거리 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Debug", meta = (ClampMin = "10.0"))
	float GuardArcDebugRadius = 200.0f;

	/** [서버] 가드/패리 브레이크 시 적용할 그로기 GE */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Effect")
	TSubclassOf<UGameplayEffect> GroggyEffect;

	/**
	 * 26.11.13 추가 - 그로기 지속 시간(초). 캐릭터 BP마다 지정 (보스는 길게, 일반 적은 짧게).
	 * GE_Groggy의 Duration이 SetByCaller(Souls.SetByCaller.Duration)여야 이 값이 적용된다.
	 * 그로기 몽타주는 이 시간 동안 Loop 섹션을 반복하다가 끝난다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Groggy", meta = (ClampMin = "0.1"))
	float GroggyDuration = 3.0f;

	/**
	 * 26.11.13 추가 - 그로기 동안 스태미나를 채울 Instant GE (Stamina Add, SetByCaller Souls.SetByCaller.StaminaDamage).
	 * GE_StaminaDamage를 그대로 지정해도 된다 (양수를 넣으면 회복). 비워 두면 그로기 중 스태미나를 채우지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Groggy")
	TSubclassOf<UGameplayEffect> GroggyStaminaRecoverEffect;

	/** 26.11.13 추가 - 그로기 중 스태미나를 채우는 간격(초). 작을수록 바가 부드럽게 찬다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Groggy", meta = (ClampMin = "0.02"))
	float GroggyStaminaRecoverInterval = 0.1f;

	/**
	 * [서버] 선행 리액션 연출을 기다리는 그로기의 최대 보류 시간(초).
	 * 몽타주 미설정 등으로 GA_HitReaction이 종료 콜백을 주지 못해도 이 시간이 지나면 그로기에 진입한다.
	 * 가장 긴 가드브레이크/패리당함 몽타주보다 넉넉하게 잡을 것.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Effect", meta = (ClampMin = "0.1"))
	float PendingGroggyTimeout = 3.0f;

	/** [서버] 패리 시 공격자에게 적용할 스태미나 감소 GE. 
	 * BP에서 GE_StaminaDamage 지정 (SetByCaller: Souls.SetByCaller.StaminaDamage) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Effect")
	TSubclassOf<UGameplayEffect> StaminaDamageEffect;

	/** [서버] 가드 피격 시 잠시 스태미나 회복을 차단하는 Duration GE
	 * BP에서 GE_RegenBlockOnHit 지정 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Effect")
	TSubclassOf<UGameplayEffect> RegenBlockOnHitEffect;

	/** [서버] 모래 공격(Souls.DamageType.Attack.Sand) 일반 피격 시 적용할 시야 방해 Duration GE
	 * BP에서 GE_SandBlind 지정 (GE의 GameplayCue가 화면 효과를 담당) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Effect")
	TSubclassOf<UGameplayEffect> SandBlindEffect;

	/**
	 * 26.11.29 추가 - 띄우기 공격(Souls.DamageType.Attack.Launch)에 맞으면 공중에 뜨는지.
	 * 일반 몹 BP에서만 켠다 (보스·정예·플레이어는 끈 채로 둔다 → 일반 피격 처리).
	 * 켜려면 이 캐릭터의 어빌리티 목록에 GA_Airborne(ULeeGameplayAbility_Airborne)도 있어야 한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Airborne")
	bool bCanBeLaunched = false;

	/** 26.11.29 추가 - 착지해 누워 있거나 일어나는 중(Status.Airborne.Down)에 받는 데미지 배율 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|Airborne", meta = (ClampMin = "0.0"))
	float DownDamageMultiplier = 1.0f;

	/**
	 * 26.12.11 추가 - 퍼펙트 가드·퍼펙트 회피 성공 때 FP를 더하는 즉시 GE (GE_FP_Change, SetByCaller Souls.SetByCaller.FP).
	 * 비어 있으면 FP를 얻지 않는다 (Enemy BP는 비워 둔다).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|FP")
	TSubclassOf<UGameplayEffect> FPChangeEffect;

	/** 26.12.11 추가 - 퍼펙트 가드 1회에 얻는 FP 점수 (10점 = 구슬 1칸) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|FP", meta = (ClampMin = "0.0"))
	float PerfectGuardFPGain = 1.0f;

	/** 26.12.11 추가 - 퍼펙트 회피 1회에 얻는 FP 점수 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lee|Defense|FP", meta = (ClampMin = "0.0"))
	float PerfectDodgeFPGain = 1.0f;

private:
	/** 26.12.11 추가 - [서버] FPChangeEffect로 FP를 Amount만큼 더한다 (0 ~ MaxFP 제한은 StatSet이 한다) */
	void GrantFP(float Amount);

};
