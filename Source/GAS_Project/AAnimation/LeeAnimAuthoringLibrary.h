// 26.12.02 신규 - 애니메이션 에셋을 에디터 Python/BP에서 고치기 위한 에디터 전용 함수 모음

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LeeAnimAuthoringLibrary.generated.h"

class UAnimMontage;

/**
 * 에디터 전용 애니메이션 저작 함수.
 * Python에서 막혀 있는 몽타주 슬롯 이름 변경을 대신한다 (캐릭터 애님 BP에 있는 슬롯과 맞추기 위함).
 */
UCLASS()
class GAS_PROJECT_API ULeeAnimAuthoringLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 몽타주의 슬롯 트랙 이름을 바꾸고 패키지를 수정됨으로 표시한다 (저장은 호출한 쪽에서).
	 * @param TrackIndex 바꿀 슬롯 트랙 번호 (보통 0)
	 * @return 바꿨으면 true
	 */
	UFUNCTION(BlueprintCallable, Category = "Lee|Animation|Authoring", meta = (DevelopmentOnly))
	static bool SetMontageSlotName(UAnimMontage* Montage, FName SlotName, int32 TrackIndex = 0);
};
