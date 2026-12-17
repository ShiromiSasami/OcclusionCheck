// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class OcclusionCheckTarget : TargetRules
{
	public OcclusionCheckTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		bOverrideBuildEnvironment = true;
		ExtraModuleNames.Add("OcclusionCheck");
	}
}
