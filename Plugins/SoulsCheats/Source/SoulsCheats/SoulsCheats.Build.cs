using UnrealBuildTool;

// 26.12.11 추가 - 게임플레이 시험용 치트 플러그인. 게임 모듈(GAS_Project)에 의존하지 않는다
public class SoulsCheats : ModuleRules
{
	public SoulsCheats(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"GameplayAbilities",
				"GameplayTags",
				"GameplayTasks",
			}
		);
	}
}
