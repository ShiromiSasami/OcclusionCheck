// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class OcclusionCheckEditorTarget : TargetRules
{
	public OcclusionCheckEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		bOverrideBuildEnvironment = true;
		ExtraModuleNames.Add("OcclusionCheck");
	}
}
