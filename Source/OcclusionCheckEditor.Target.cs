// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class OcclusionCheckEditorTarget : TargetRules
{
	public OcclusionCheckEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		bOverrideBuildEnvironment = true;
		ExtraModuleNames.Add("OcclusionCheck");
	}
}
