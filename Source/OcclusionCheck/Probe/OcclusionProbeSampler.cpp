// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Probe/OcclusionProbeSampler.h"
#include "Probe/OcclusionProbeSource.h"

DEFINE_LOG_CATEGORY(LogOcclusionProbe);

bool FOcclusionProbeSampler::Sample(const UWorld& World, const FVector& WorldLocation, EOcclusionProbeSourceType Preference, FOcclusionProbeSample& OutSample)
{
	EOcclusionProbeSourceType NewResolvedSourceType = EOcclusionProbeSourceType::None;

	auto TrySource = [&](const IOcclusionProbeSource& Source) -> bool
	{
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

	if (NewResolvedSourceType != ResolvedSourceType)
	{
		UE_LOG(LogOcclusionProbe, Log, TEXT("Occlusion probe source resolved to %s"), LexToString(NewResolvedSourceType));
		ResolvedSourceType = NewResolvedSourceType;
	}

	return NewResolvedSourceType != EOcclusionProbeSourceType::None;
}
