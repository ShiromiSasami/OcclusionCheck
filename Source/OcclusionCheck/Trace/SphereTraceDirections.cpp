// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Trace/SphereTraceDirections.h"

void FSphereTraceDirections::Generate(int32 NumDirections, TArray<FVector>& OutDirections)
{
	OutDirections.Reset();

	if (NumDirections <= 0)
	{
		return;
	}

	OutDirections.Reserve(NumDirections);

	const double GoldenAngle = UE_DOUBLE_PI * (3.0 - FMath::Sqrt(5.0));

	for (int32 Index = 0; Index < NumDirections; ++Index)
	{
		const double Z = 1.0 - 2.0 * (Index + 0.5) / NumDirections;

		const double RingRadius = FMath::Sqrt(FMath::Max(0.0, 1.0 - Z * Z));
		const double Azimuth = GoldenAngle * Index;

		OutDirections.Emplace(RingRadius * FMath::Cos(Azimuth), RingRadius * FMath::Sin(Azimuth), Z);
	}
}
