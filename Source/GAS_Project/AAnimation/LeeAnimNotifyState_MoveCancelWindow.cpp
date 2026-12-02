// 26.11.29 신규 - 공격 몽타주 이동 취소 구간 AnimNotifyState

#include "LeeAnimNotifyState_MoveCancelWindow.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GAS_Project/MyTags.h"

// 생성자 — 에디터 타임라인 색 지정 (Move Lock의 빨강과 구분되는 초록)
ULeeAnimNotifyState_MoveCancelWindow::ULeeAnimNotifyState_MoveCancelWindow()
{
#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(60, 200, 90, 255);
#endif
}

// 구간 시작 — 이동 취소 가능 태그 +1 (입력을 받는 쪽이 로컬 클라이언트라 권한 검사 없이 각 머신에서 붙인다)
void ULeeAnimNotifyState_MoveCancelWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner))
	{
		ASC->AddLooseGameplayTag(MyTags::Souls::Status_MoveCancelable);
	}
}

// 구간 끝(몽타주가 끊겨도 호출됨) — 이동 취소 가능 태그 -1
void ULeeAnimNotifyState_MoveCancelWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner);
	if (ASC && ASC->GetTagCount(MyTags::Souls::Status_MoveCancelable) > 0)
	{
		ASC->RemoveLooseGameplayTag(MyTags::Souls::Status_MoveCancelable);
	}
}

// 몽타주 타임라인에 보일 이름
FString ULeeAnimNotifyState_MoveCancelWindow::GetNotifyName_Implementation() const
{
	return TEXT("Move Cancel Window");
}
