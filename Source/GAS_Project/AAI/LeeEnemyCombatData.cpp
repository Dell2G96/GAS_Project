// 26.12.02 신규 - 적 1종의 전투 값·공격 목록을 모은 데이터 에셋

#include "LeeEnemyCombatData.h"

#include "GameFramework/Pawn.h"
#include "GAS_Project/AAI/LeePlayerBotController.h"

// Pawn이면 그 컨트롤러, 컨트롤러면 그대로 ALeePlayerBotController로 보고 CombatData를 돌려준다
const ULeeEnemyCombatData* ULeeEnemyCombatData::FindForActor(const AActor* PawnOrController)
{
	const ALeePlayerBotController* Controller = Cast<ALeePlayerBotController>(PawnOrController);
	if (!Controller)
	{
		if (const APawn* Pawn = Cast<APawn>(PawnOrController))
		{
			Controller = Cast<ALeePlayerBotController>(Pawn->GetController());
		}
	}
	return Controller ? Controller->CombatData.Get() : nullptr;
}
