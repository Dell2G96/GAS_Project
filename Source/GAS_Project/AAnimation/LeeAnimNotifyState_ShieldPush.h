// 26.12.01 신규 - 방패 밀치기 구간 AnimNotifyState

#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeHitOverride.h"
#include "LeeAnimNotifyState_ShieldPush.generated.h"

/**
 * 방패 밀치기 구간. 공격자 정면 박스에 닿은 적대 대상을 붙잡아(ULeeGameplayAbility_ShieldPushed) 함께 밀고 간다.
 * 잡혀 있는 동안 DamageInterval마다 공격 GA로 히트 이벤트를 보내 데미지(가드 시 스태미나)를 주고,
 * 구간이 정상으로 끝나면 FinalKnockback으로 튕겨낸다. 몽타주가 끊기면(패리당함·그로기) 놓기만 한다. 서버에서만 동작.
 */
UCLASS(DisplayName = "Lee Shield Push")
class GAS_PROJECT_API ULeeAnimNotifyState_ShieldPush : public UAnimNotifyState, public ILeeHitOverrideProvider
{
	GENERATED_BODY()

public:
	ULeeAnimNotifyState_ShieldPush();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;

	virtual FString GetNotifyName_Implementation() const override;

	// ILeeHitOverrideProvider — 공격 GA가 반복 데미지 히트 이벤트에서 이 값을 읽는다
	virtual const FLeeHitOverride& GetHitOverride() const override { return HitOverride; }

protected:
	/** 붙잡기 판정 박스의 절반 크기 (X=앞뒤, Y=좌우, Z=위아래) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Grab")
	FVector GrabBoxExtent = FVector(60.0f, 80.0f, 90.0f);

	/** 공격자 위치에서 판정 박스 중심까지 앞쪽 거리 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Grab")
	float GrabBoxForward = 100.0f;

	/** 붙잡힌 대상을 공격자 정면 몇 cm에 붙여 둘지 (두 캡슐 반경 합보다 커야 몸이 겹치지 않는다) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Grab", meta = (ClampMin = "0.0"))
	float HoldDistance = 150.0f;

	/** 붙잡힌 동안 데미지를 주는 간격(초). 닿는 순간 한 번, 그 뒤 이 간격마다 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Damage", meta = (ClampMin = "0.05"))
	float DamageInterval = 0.3f;

	/**
	 * 반복 데미지 한 번의 값. 기본으로 데미지 5, 넉백 없음, 히트스톱 없음으로 덮어쓴다
	 * (매 타격 넉백·히트스톱이 들어가면 밀기가 끊기고 공격자도 멈추기 때문)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Damage")
	FLeeHitOverride HitOverride;

	/** 구간이 정상으로 끝날 때 붙잡힌 대상을 튕겨낼 넉백 (공격자 Yaw 기준) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Release")
	FLeeKnockbackParams FinalKnockback;

	/** 판정 충돌 채널 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Filter")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Pawn;

	/** 지정한 태도(기본 Hostile)인 대상만 붙잡는다 */
	UPROPERTY(EditAnywhere, Category = "Lee|ShieldPush|Filter")
	TEnumAsByte<ETeamAttitude::Type> TargetTeam = ETeamAttitude::Hostile;

	/** 판정 박스 디버그 표시 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|ShieldPush|Debug")
	bool bDrawDebug = false;

private:
	struct FGrabbedVictim
	{
		TWeakObjectPtr<AActor> Actor;
		float NextDamageTime = 0.0f;
	};

	struct FShieldPushRuntime
	{
		/** 구간이 끝나는 월드 시각 (피해자 루트모션 유지 시간 계산용) */
		float EndTime = 0.0f;
		/** 지금 붙잡고 있는 대상 */
		TArray<FGrabbedVictim> Grabbed;
		/** 이 구간에서 이미 풀려난 대상 (퍼펙트 가드 등) — 다시 잡지 않는다 */
		TSet<TWeakObjectPtr<AActor>> Released;
	};

	// 같은 노티파이가 여러 캐릭터 몽타주에서 동시에 돌 수 있으니 메시 기준으로 상태 보관
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FShieldPushRuntime> RuntimeMap;

	// 서버 게임 월드에서만 동작
	bool ShouldRun(const USkeletalMeshComponent* MeshComp) const;

	// 공격자 정면 박스에서 새 대상을 찾아 붙잡는다
	void GrabNewVictims(AActor* OwnerActor, FShieldPushRuntime& Runtime) const;

	// 공격자에게 히트 이벤트(Abilities.Enemy.Trace)를 보내 공격 GA가 데미지를 적용하게 한다 (WeaponTrace와 같은 규약)
	void SendDamageHit(AActor* OwnerActor, AActor* VictimActor) const;
};
