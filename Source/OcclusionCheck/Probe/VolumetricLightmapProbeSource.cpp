// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Probe/VolumetricLightmapProbeSource.h"
#include "Engine/Level.h"
#include "Engine/MapBuildDataRegistry.h"
#include "Engine/World.h"
#include "PrecomputedVolumetricLightmap.h"
#include "Probe/VoxelLayerExtent.h"
#include "RenderUtils.h"

namespace
{
	/** 0〜1のRGB成分から符号付きのSky Bent Normalを復元する。 */
	FVector UnpackSkyBentNormal(const FLinearColor& Packed)
	{
		return FVector(Packed.R * 2.0f - 1.0f, Packed.G * 2.0f - 1.0f, Packed.B * 2.0f - 1.0f);
	}
}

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
	OutSample = FOcclusionProbeSample{};
	const FPrecomputedVolumetricLightmapData* Data = FindVolumetricLightmapData(World, WorldLocation);
	if (Data == nullptr)
	{
		return false;
	}

	const FVector IndirectionCoordinate = ComputeIndirectionCoordinate(WorldLocation, Data->GetBounds(), Data->IndirectionTextureDimensions);

	FIntVector BrickOffset;
	int32 BrickSizeFromIndirection = 0;
	SampleIndirectionTexture(IndirectionCoordinate, Data->IndirectionTextureDimensions, Data->IndirectionTexture.Data.GetData(), BrickOffset, BrickSizeFromIndirection);

	if (BrickSizeFromIndirection <= 0)
	{
		return false;
	}

	const FVector BrickTextureCoordinate = ComputeBrickTextureCoordinate(IndirectionCoordinate, BrickOffset, BrickSizeFromIndirection, Data->BrickSize);

	bool bReadAnyLayer = false;

	if (VoxelLayerExtent::HasFullVoxelData(Data->BrickData.SkyBentNormal.Data.Num(), Data->BrickDataDimensions, sizeof(FColor)))
	{
		const FLinearColor Packed = FilteredVolumeLookup<FColor>(BrickTextureCoordinate, Data->BrickDataDimensions, (const FColor*)Data->BrickData.SkyBentNormal.Data.GetData());

		const FVector BentNormal = UnpackSkyBentNormal(Packed);

		OutSample.SkyVisibility = FMath::Clamp(static_cast<float>(BentNormal.Size()), 0.0f, 1.0f);
		OutSample.bSkyVisibilityAvailable = true;
		bReadAnyLayer = true;
	}

	if (VoxelLayerExtent::HasFullVoxelData(Data->BrickData.DirectionalLightShadowing.Data.Num(), Data->BrickDataDimensions, sizeof(uint8)))
	{
		const FLinearColor Unpacked = FilteredVolumeLookup<uint8>(BrickTextureCoordinate, Data->BrickDataDimensions, (const uint8*)Data->BrickData.DirectionalLightShadowing.Data.GetData());
		OutSample.DirectionalLightShadowing = FMath::Clamp(Unpacked.R, 0.0f, 1.0f);
		OutSample.bDirectionalShadowingAvailable = true;
		bReadAnyLayer = true;
	}

	return bReadAnyLayer;
}
