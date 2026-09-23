// Copyright Epic Games, Inc. All Rights Reserved.

#include "Trace/SphereTraceDirections.h"

void FSphereTraceDirections::Generate(int32 NumDirections, TArray<FVector>& OutDirections)
{
	OutDirections.Reset();

	if (NumDirections <= 0)
	{
		return;
	}

	OutDirections.Reserve(NumDirections);

	// Golden angle in radians. Computed in double and once per call rather than per sample, since the
	// azimuth accumulates it NumDirections times and a float's error would drift visibly by the last few.
	const double GoldenAngle = UE_DOUBLE_PI * (3.0 - FMath::Sqrt(5.0));

	for (int32 Index = 0; Index < NumDirections; ++Index)
	{
		// The +0.5 offset centers each sample in its band, which keeps the first and last directions off
		// the exact poles and leaves the set symmetric about the equator.
		const double Z = 1.0 - 2.0 * (Index + 0.5) / NumDirections;

		// Max() guards the square root against a Z that lands a hair outside [-1, 1] through rounding.
		const double RingRadius = FMath::Sqrt(FMath::Max(0.0, 1.0 - Z * Z));
		const double Azimuth = GoldenAngle * Index;

		OutDirections.Emplace(RingRadius * FMath::Cos(Azimuth), RingRadius * FMath::Sin(Azimuth), Z);
	}
}
