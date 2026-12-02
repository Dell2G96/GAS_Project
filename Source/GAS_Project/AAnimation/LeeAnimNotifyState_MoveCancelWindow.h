// 26.11.29 신규 - 공격 몽타주 이동 취소 구간 AnimNotifyState

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "LeeAnimNotifyState_MoveCancelWindow.generated.h"

/**
 * 공격 몽타주 구간 동안 ASC에 Souls.Status.MoveCancelable 태그를 붙이는 노티파이 스테이트.
 * 이 구간에서 방향키를 누르면 LeeHeroComponent가 공격(bAllowMoveCancel이 켜진 플레이어 공격)을 끝내 바로 이동하게 한다.
 * 배치 규칙: 그 몽타주의 ComboTransition 노티파이 이후, 마지막 무기 Trace가 끝난 뒤에 둔다 (콤보·판정과 겹치지 않게).
 */
UCLASS(DisplayName = "Lee Move Cancel Window")
class GAS_PROJECT_API ULeeAnimNotifyState_MoveCancelWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	ULeeAnimNotifyState_MoveCancelWindow();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;

	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;

	virtual FString GetNotifyName_Implementation() const override;
};
