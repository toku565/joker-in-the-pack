using UnrealBuildTool;

public class JokerInThePackEditorTarget : TargetRules
{
	public JokerInThePackEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("JokerInThePack");
	}
}
