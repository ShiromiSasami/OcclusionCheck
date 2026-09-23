// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Pure arithmetic for deciding whether a volumetric lightmap's CPU-side layer buffer holds a full
 * complement of voxels for its dimensions. Takes the buffer's byte count rather than an engine layer
 * type, so it can be verified without a world or any baked data.
 */
namespace VoxelLayerExtent
{
	/**
	 * Computes the voxel count as the product of Dimensions in int64. int32 would overflow for large
	 * brick dimensions, and a wrapped value that happens to match the buffer length would let a
	 * short buffer slip past HasFullVoxelData() and be read out of bounds.
	 */
	OCCLUSIONCHECK_API int64 ComputeVoxelCount(const FIntVector& Dimensions);

	/**
	 * Returns whether LayerDataNum holds a positive voxel count's worth of data and matches
	 * VoxelCount * BytesPerVoxel exactly, not just at least that many bytes. Each layer is discarded
	 * independently once uploaded to the GPU, so a buffer that happens to be large enough but actually
	 * belongs to a different layer must not be accepted. SampleIndirectionTexture() and
	 * FilteredVolumeLookup() do no bounds checking of their own, so reading without this check first
	 * can run past the end of the buffer in Shipping (TArray::operator[] doesn't range-check there).
	 * The engine asserts the same invariant for the indirection texture in
	 * InterpolateVolumetricLightmap() (Runtime/Renderer/Private/LightMapRendering.cpp).
	 * BytesPerVoxel is expected to be a positive value derived from a compile-time sizeof() at every
	 * call site; non-positive values are not a supported input.
	 */
	OCCLUSIONCHECK_API bool HasFullVoxelData(int32 LayerDataNum, const FIntVector& Dimensions, int32 BytesPerVoxel);
}
