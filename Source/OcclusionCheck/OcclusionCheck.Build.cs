// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class OcclusionCheck : ModuleRules
{
	public OcclusionCheck(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Sources live in responsibility subfolders (CubeDepth/, Probe/, Trace/, ...) and include each
		// other by module-root-relative path, so the module root itself has to be an include path.
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"RHI",
			"RenderCore"
		});
	}
}
