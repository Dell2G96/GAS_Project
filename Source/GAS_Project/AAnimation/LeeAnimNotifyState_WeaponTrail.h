// 26.12.04 신규 - 장착 무기의 칼날을 따라 검 트레일 나이아가라를 켜는 노티파이 스테이트

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "LeeAnimNotifyState_WeaponTrail.generated.h"

class UMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;

// 공격 구간 동안 장착 무기(장비 시스템이 스폰한 무기 액터)의 칼날에 검 트레일을 붙인다.
// 칼날 중앙(BaseSocket~TipSocket 중간)에 붙이고 Z축을 칼끝 방향으로 돌리며, 칼날 길이를 트레일 폭 파라미터로 넘긴다.
UCLASS(meta = (DisplayName = "Lee Weapon Trail"))
class GAS_PROJECT_API ULeeAnimNotifyState_WeaponTrail : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	ULeeAnimNotifyState_WeaponTrail();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** 켤 트레일 나이아가라 시스템 */
	UPROPERTY(EditAnywhere, Category = "Lee|WeaponTrail")
	TObjectPtr<UNiagaraSystem> TrailSystem;

	/** 쌍수일 때 어느 무기인지 — 장비가 캐릭터에 붙은 소켓 이름. 비우면 칼날 소켓을 가진 첫 무기 */
	UPROPERTY(EditAnywhere, Category = "Lee|WeaponTrail")
	FName EquipmentAttachSocket;

	/** 칼날 손잡이 쪽 소켓 (공격 판정과 같은 소켓) */
	UPROPERTY(EditAnywhere, Category = "Lee|WeaponTrail")
	FName BaseSocket = TEXT("WeaponBase");

	/** 칼끝 소켓 */
	UPROPERTY(EditAnywhere, Category = "Lee|WeaponTrail")
	FName TipSocket = TEXT("WeaponTip");

	/** 칼날 길이에 곱할 트레일 폭 배율 */
	UPROPERTY(EditAnywhere, Category = "Lee|WeaponTrail", meta = (ClampMin = "0.0"))
	float WidthScale = 1.0f;

	/** 폭을 받을 나이아가라 사용자 파라미터 이름(User. 제외). 시스템에 없으면 시스템 기본 폭을 쓴다 */
	UPROPERTY(EditAnywhere, Category = "Lee|WeaponTrail")
	FName WidthParameterName = TEXT("TrailWidth");

private:
	/** 칼날 소켓 두 개를 모두 가진 무기 메시를 찾는다 */
	UMeshComponent* FindBladeMesh(USkeletalMeshComponent* MeshComp) const;

	/** 캐릭터 메시별로 켜 둔 트레일 (같은 몽타주를 여러 캐릭터가 동시에 재생할 수 있음) */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, TWeakObjectPtr<UNiagaraComponent>> ActiveTrails;
};
