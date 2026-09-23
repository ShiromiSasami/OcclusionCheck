// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "OcclusionProbeSample.generated.h"

/**
 * Which Lightmass-baked container a probe value comes from, and (as a component property) which one
 * the user wants to read from.
 *
 * The two containers are the two settings of World Settings > Lightmass > Volume Lighting Method:
 * VLM_VolumetricLightmap fills the volumetric lightmap brick data, VLM_SparseVolumeLightingSamples
 * fills the older sparse sample octree. A level only ever has one of them.
 */
UENUM(BlueprintType)
enum class EOcclusionProbeSourceType : uint8
{
	/** Selection only: use VolumetricLightmap when it has data, otherwise VolumeLightingSamples. Never reported as a resolved source. */
	Auto,

	/** Volumetric lightmap brick data (World Settings > Lightmass > Volume Lighting Method = Volumetric Lightmap). */
	VolumetricLightmap,

	/** Sparse volume lighting sample octree (Volume Lighting Method = Sparse Volume Lighting Samples). */
	VolumeLightingSamples,

	/** Resolved source only: no baked probe data is readable in this world. */
	None
};

/**
 * Human-readable name for a probe source, for logging and on-screen debug text. Kept next to the enum
 * rather than on FOcclusionProbeSampler so stringifying a value doesn't pull in the sampler (and with it
 * both probe source implementations); inline because this header has no .cpp of its own.
 */
inline const TCHAR* LexToString(EOcclusionProbeSourceType SourceType)
{
	switch (SourceType)
	{
	case EOcclusionProbeSourceType::Auto:
		return TEXT("Auto");
	case EOcclusionProbeSourceType::VolumetricLightmap:
		return TEXT("VolumetricLightmap");
	case EOcclusionProbeSourceType::VolumeLightingSamples:
		return TEXT("VolumeLightingSamples");
	case EOcclusionProbeSourceType::None:
		return TEXT("None");
	default:
		return TEXT("Unknown");
	}
}

/**
 * One Lightmass-baked probe value interpolated at a world position, as read by an IOcclusionProbeSource.
 *
 * Both quantities are baked by Lightmass per probe: the sky bent normal's *length* is the fraction of
 * the sky hemisphere visible from that point (baked sky AO), and DirectionalLightShadowing is how much
 * of the scene's directional light reaches it. Defaults are the fully-open case, matching the
 * "unsampled = open" convention FCubeFaceAggregator uses for the scene-capture path.
 */
struct OCCLUSIONCHECK_API FOcclusionProbeSample
{
	/** Sky bent normal length in [0, 1]. 1 = whole sky visible, 0 = fully enclosed. Only meaningful when bHasSkyVisibility. */
	float SkyVisibility = 1.0f;

	/** Baked directional light shadowing in [0, 1]. 1 = the directional light reaches this point, 0 = fully shadowed. */
	float DirectionalLightShadowing = 1.0f;

	/**
	 * False when the level's bake has no sky bent normal layer at all. Lightmass only generates it when
	 * the level has a stationary Sky Light, so a level lit without one produces valid samples whose
	 * SkyVisibility must not be trusted.
	 */
	bool bHasSkyVisibility = false;

	/** False when no baked data covers the queried position; every other field is then meaningless. */
	bool bValid = false;
};
