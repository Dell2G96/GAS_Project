// 26.12.02 신규 - 애니메이션 에셋을 에디터 Python/BP에서 고치기 위한 에디터 전용 함수 모음

#include "LeeAnimAuthoringLibrary.h"

#include "Animation/AnimMontage.h"

// 몽타주 슬롯 트랙 이름을 바꾼다 (에디터에서만 동작)
bool ULeeAnimAuthoringLibrary::SetMontageSlotName(UAnimMontage* Montage, FName SlotName, int32 TrackIndex)
{
#if WITH_EDITOR
	if (!Montage || SlotName.IsNone() || !Montage->SlotAnimTracks.IsValidIndex(TrackIndex))
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeAnimAuthoring] SetMontageSlotName 실패: 몽타주 %s, 트랙 %d"), *GetNameSafe(Montage), TrackIndex);
		return false;
	}

	Montage->Modify();
	Montage->SlotAnimTracks[TrackIndex].SlotName = SlotName;
	Montage->MarkPackageDirty();
	UE_LOG(LogTemp, Log, TEXT("[LeeAnimAuthoring] %s 슬롯 트랙 %d → %s"), *Montage->GetName(), TrackIndex, *SlotName.ToString());
	return true;
#else
	return false;
#endif
}
