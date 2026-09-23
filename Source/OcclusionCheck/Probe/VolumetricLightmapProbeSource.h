// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSource.h"

class UWorld;
class FPrecomputedVolumetricLightmapData;

/**
 * Reads Lightmass-baked volumetric lightmap brick data straight off the CPU: sky visibility from the
 * sky bent normal layer's length and directional light shadowing from its own layer, both trilinearly
 * interpolated at an arbitrary world position.
 *
 * Follows the same CPU path the engine uses for dynamic objects, InterpolateVolumetricLightmap() in
 * Runtime/Renderer/Private/LightMapRendering.cpp, but reads only the two layers this class needs and
 * decodes the sky bent normal the way Shaders/Private/VolumetricLightmapShared.ush's
 * GetVolumetricLightmapSkyBentNormal() does (see the .cpp for why that differs from the CPU path).
 */
class OCCLUSIONCHECK_API FVolumetricLightmapProbeSource : public IOcclusionProbeSource
{
public:
	virtual EOcclusionProbeSourceType GetSourceType() const override { return EOcclusionProbeSourceType::VolumetricLightmap; }
	virtual bool Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const override;

private:
	/** Returns the CPU-readable volumetric lightmap data covering WorldLocation, persistent level first, or nullptr. */
	static const FPrecomputedVolumetricLightmapData* FindVolumetricLightmapData(const UWorld& World, const FVector& WorldLocation);

	/** Returns Level's volumetric lightmap data if it covers WorldLocation and is still CPU-readable, else nullptr. */
	static const FPrecomputedVolumetricLightmapData* GetLevelData(const UWorld& World, ULevel* Level, const FVector& WorldLocation);
};
