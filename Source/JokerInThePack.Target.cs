using UnrealBuildTool;

public class JokerInThePackTarget : TargetRules
{
	public JokerInThePackTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("JokerInThePack");
	}
}
