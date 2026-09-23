// Copyright Epic Games, Inc. All Rights Reserved.

#include "Probe/VolumetricLightmapProbeSource.h"
#include "Engine/Level.h"
#include "Engine/MapBuildDataRegistry.h"
#include "Engine/World.h"
#include "PrecomputedVolumetricLightmap.h"
#include "Probe/VoxelLayerExtent.h"
#include "RenderUtils.h"

const FPrecomputedVolumetricLightmapData* FVolumetricLightmapProbeSource::GetLevelData(const UWorld& World, ULevel* Level, const FVector& WorldLocation)
{
	if (Level == nullptr)
	{
		return nullptr;
	}

	UMapBuildDataRegistry* Registry = UMapBuildDataRegistry::Get(Level, const_cast<UWorld*>(&World));
	if (Registry == nullptr)
	{
		return nullptr;
	}

	const FPrecomputedVolumetricLightmapData* Data = Registry->GetLevelPrecomputedVolumetricLightmapBuildData(Level->LevelBuildDataId);
	if (Data == nullptr)
	{
		return nullptr;
	}

	if (!Data->GetBounds().IsInside(WorldLocation))
	{
		return nullptr;
	}

	// A cooked build discards the CPU copy of the indirection/brick data (the engine sets
	// bNeedsCPUAccess = GIsEditor), so missing IndirectionTexture data here is an expected degradation,
	// not an error: stay silent and let FOcclusionProbeSampler report it once. A buffer that is present
	// but doesn't match IndirectionTextureDimensions is rejected the same way rather than indexed.
	if (Data->BrickSize <= 0 || !VoxelLayerExtent::HasFullVoxelData(Data->IndirectionTexture.Data.Num(), Data->IndirectionTextureDimensions, sizeof(uint8) * 4))
	{
		return nullptr;
	}

	return Data;
}

const FPrecomputedVolumetricLightmapData* FVolumetricLightmapProbeSource::FindVolumetricLightmapData(const UWorld& World, const FVector& WorldLocation)
{
	if (!IsStaticLightingAllowed())
	{
		return nullptr;
	}

	if (const FPrecomputedVolumetricLightmapData* PersistentLevelData = GetLevelData(World, World.PersistentLevel, WorldLocation))
	{
		return PersistentLevelData;
	}

	for (ULevel* Level : World.GetLevels())
	{
		if (Level == World.PersistentLevel)
		{
			continue;
		}

		if (const FPrecomputedVolumetricLightmapData* LevelData = GetLevelData(World, Level, WorldLocation))
		{
			return LevelData;
		}
	}

	return nullptr;
}

bool FVolumetricLightmapProbeSource::Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const
{
	const FPrecomputedVolumetricLightmapData* Data = FindVolumetricLightmapData(World, WorldLocation);
	if (Data == nullptr)
	{
		return false;
	}

	// Mirrors InterpolateVolumetricLightmap() in Runtime/Renderer/Private/LightMapRendering.cpp, minus
	// the ambient/SH layers this class doesn't need. SampleIndirectionTextureWithSubLevel() is the
	// scene-wide variant used there to hop across sub-level brick data merged into one atlas; we read a
	// single level's FPrecomputedVolumetricLightmapData directly, so the plain SampleIndirectionTexture()
	// is the right one here.
	const FVector IndirectionCoordinate = ComputeIndirectionCoordinate(WorldLocation, Data->GetBounds(), Data->IndirectionTextureDimensions);

	FIntVector BrickOffset;
	int32 BrickSizeFromIndirection = 0;
	SampleIndirectionTexture(IndirectionCoordinate, Data->IndirectionTextureDimensions, Data->IndirectionTexture.Data.GetData(), BrickOffset, BrickSizeFromIndirection);

	// ComputeBrickTextureCoordinate() divides by the indirection brick size, so a zero read out of the
	// indirection texture would produce a non-finite coordinate that then feeds the brick lookups.
	if (BrickSizeFromIndirection <= 0)
	{
		return false;
	}

	const FVector BrickTextureCoordinate = ComputeBrickTextureCoordinate(IndirectionCoordinate, BrickOffset, BrickSizeFromIndirection, Data->BrickSize);

	// Each brick layer is discarded independently once uploaded to the GPU (and a cooked build drops the
	// CPU copy entirely), so finding a brick is not the same as reading a value out of it.
	bool bReadAnyLayer = false;

	if (VoxelLayerExtent::HasFullVoxelData(Data->BrickData.SkyBentNormal.Data.Num(), Data->BrickDataDimensions, sizeof(FColor)))
	{
		const FLinearColor Packed = FilteredVolumeLookup<FColor>(BrickTextureCoordinate, Data->BrickDataDimensions, (const FColor*)Data->BrickData.SkyBentNormal.Data.GetData());

		// (R,G,B) are a signed vector packed into [0,1] with a 0.5 bias, per the shader-side decode in
		// GetVolumetricLightmapSkyBentNormal() (Engine/Shaders/Private/VolumetricLightmapShared.ush:130,
		// "xyz * 2 - 1") and the sparse-sample writer FVolumeLightingSample::SetPackedSkyBentNormal()
		// (Runtime/Engine/Public/PrecomputedLightVolume.h), which packs with the same 0.5 bias. The CPU
		// path in LightMapRendering.cpp skips this *2-1 step, but matching it here would push outdoor
		// sky visibility above 1 and skew the bent normal's direction, so we follow the shader instead.
		const FVector BentNormal(Packed.R * 2.0f - 1.0f, Packed.G * 2.0f - 1.0f, Packed.B * 2.0f - 1.0f);

		// The engine swaps X/Z here to undo a BGRA->RGBA channel swap done at import time, but we only
		// use the vector's length, which is unaffected by which axis is which, so the swap is skipped.
		OutSample.SkyVisibility = FMath::Clamp(static_cast<float>(BentNormal.Size()), 0.0f, 1.0f);
		OutSample.bHasSkyVisibility = true;
		bReadAnyLayer = true;
	}

	if (VoxelLayerExtent::HasFullVoxelData(Data->BrickData.DirectionalLightShadowing.Data.Num(), Data->BrickDataDimensions, sizeof(uint8)))
	{
		const FLinearColor Unpacked = FilteredVolumeLookup<uint8>(BrickTextureCoordinate, Data->BrickDataDimensions, (const uint8*)Data->BrickData.DirectionalLightShadowing.Data.GetData());
		OutSample.DirectionalLightShadowing = FMath::Clamp(Unpacked.R, 0.0f, 1.0f);
		bReadAnyLayer = true;
	}

	// Reporting success with both quantities still at their fully-open defaults would satisfy the
	// letter of "returned true" while breaking what it means: UProbeOcclusionCheckComponent would treat
	// the sample as real, its "no baked probe data readable" warning would never fire, and an Auto
	// preference would stop here instead of falling through to the sparse-sample source -- leaving the
	// owner permanently open with nothing logged. Only DirectionalLightShadowing can reach that
	// silently; SkyVisibility has bHasSkyVisibility and a warning of its own.
	if (!bReadAnyLayer)
	{
		return false;
	}

	OutSample.bValid = true;
	return true;
}
