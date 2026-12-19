// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Probe/VoxelLayerExtent.h"

namespace VoxelLayerExtent
{
int64 ComputeVoxelCount(const FIntVector& Dimensions)
{
	return static_cast<int64>(Dimensions.X) * Dimensions.Y * Dimensions.Z;
}

bool HasFullVoxelData(int32 LayerDataNum, const FIntVector& Dimensions, int32 BytesPerVoxel)
{
	const int64 VoxelCount = ComputeVoxelCount(Dimensions);
	return VoxelCount > 0 && LayerDataNum == VoxelCount * BytesPerVoxel;
}
}
