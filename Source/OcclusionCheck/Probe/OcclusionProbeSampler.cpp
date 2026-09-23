// Copyright Epic Games, Inc. All Rights Reserved.

#include "Probe/OcclusionProbeSampler.h"
#include "Probe/OcclusionProbeSource.h"

DEFINE_LOG_CATEGORY(LogOcclusionProbe);

bool FOcclusionProbeSampler::Sample(const UWorld& World, const FVector& WorldLocation, EOcclusionProbeSourceType Preference, FOcclusionProbeSample& OutSample)
{
	EOcclusionProbeSourceType NewResolvedSourceType = EOcclusionProbeSourceType::None;

	auto TrySource = [&](const IOcclusionProbeSource& Source) -> bool
	{
		// Each attempt reads into its own sample and only commits on success. Auto below hands the same
		// OutSample to a second source after the first one fails, so writing straight into it would make
		// the caller's result depend on a source having touched nothing on the way to returning false --
		// an invariant IOcclusionProbeSource does not ask implementations for. Committing only on success
		// keeps the fallback correct whatever an implementation does with the sample it was handed.
		FOcclusionProbeSample Candidate;
		if (!Source.Sample(World, WorldLocation, Candidate))
		{
			return false;
		}

		OutSample = Candidate;
		NewResolvedSourceType = Source.GetSourceType();
		return true;
	};

	switch (Preference)
	{
	case EOcclusionProbeSourceType::Auto:
		// The volumetric lightmap is the default Volume Lighting Method, so try it first; a level built
		// with sparse samples instead simply has no volumetric lightmap data and falls through.
		if (!TrySource(VolumetricLightmapSource))
		{
			TrySource(VolumeLightingSampleSource);
		}
		break;

	case EOcclusionProbeSourceType::VolumetricLightmap:
		TrySource(VolumetricLightmapSource);
		break;

	case EOcclusionProbeSourceType::VolumeLightingSamples:
		TrySource(VolumeLightingSampleSource);
		break;

	case EOcclusionProbeSourceType::None:
	default:
		break;
	}

	// Only log when the resolved source changes: Sample() is called once per probe per SampleInterval,
	// so logging every call would spam the log.
	if (NewResolvedSourceType != ResolvedSourceType)
	{
		UE_LOG(LogOcclusionProbe, Log, TEXT("Occlusion probe source resolved to %s"), LexToString(NewResolvedSourceType));
		ResolvedSourceType = NewResolvedSourceType;
	}

	return NewResolvedSourceType != EOcclusionProbeSourceType::None;
}
