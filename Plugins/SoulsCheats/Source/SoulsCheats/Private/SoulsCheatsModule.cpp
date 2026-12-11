#include "Modules/ModuleManager.h"
#include "GameFramework/CheatManager.h"
#include "SoulsCheatExtension.h"

// 26.12.11 추가 - 치트 관리자가 만들어질 때마다 Souls 치트 확장을 붙이는 모듈
class FSoulsCheatsModule : public IModuleInterface
{
public:
	// 모듈 시작 — 치트 관리자 생성 이벤트에 등록 (개발 빌드에서만, Shipping에는 치트 관리자가 없다)
	virtual void StartupModule() override
	{
#if UE_WITH_CHEAT_MANAGER
		CheatManagerCreatedHandle = UCheatManager::RegisterForOnCheatManagerCreated(FOnCheatManagerCreated::FDelegate::CreateLambda(
			[](UCheatManager* CheatManager)
			{
				CheatManager->AddCheatManagerExtension(NewObject<USoulsCheatExtension>(CheatManager));
			}));
#endif
	}

	// 모듈 종료 — 등록 해제
	virtual void ShutdownModule() override
	{
#if UE_WITH_CHEAT_MANAGER
		UCheatManager::UnregisterFromOnCheatManagerCreated(CheatManagerCreatedHandle);
#endif
	}

private:
	FDelegateHandle CheatManagerCreatedHandle;
};

IMPLEMENT_MODULE(FSoulsCheatsModule, SoulsCheats)
