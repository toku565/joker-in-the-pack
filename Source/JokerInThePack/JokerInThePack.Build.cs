using UnrealBuildTool;

public class JokerInThePack : ModuleRules
{
	public JokerInThePack(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// サブフォルダ (Core/, Cards/, Game/) を "Core/xxx.h" の形で include する
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"ProceduralMeshComponent",
			"MeshDescription",
			"StaticMeshDescription",
			"RenderCore",
			"RHI",
			"AssetRegistry",
			"OnlineSubsystem",
			"OnlineSubsystemUtils",
		});

		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });   // 今のモニターを調べる (ApplyWindowNow)

		// Steam (実績・ランキング)。Windows だけ。Steam が無い環境では、何もせず動く
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicDefinitions.Add("JIP_WITH_STEAM=1");
			AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
			PrivateDependencyModuleNames.Add("SteamShared");
			PublicSystemLibraries.Add("Crypt32.lib");
		}
		else
		{
			PublicDefinitions.Add("JIP_WITH_STEAM=0");
		}

		// Core/ は Unreal 非依存の純C++ (std を使う)。例外は使わない。
		bEnableExceptions = false;
	}
}
