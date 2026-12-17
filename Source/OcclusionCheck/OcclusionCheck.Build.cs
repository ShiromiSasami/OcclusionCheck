// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

/** 遮蔽率による屋内外判定モジュールのビルド設定。モジュールルートを include パスに追加する。 */
public class OcclusionCheck : ModuleRules
{
	public OcclusionCheck(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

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
