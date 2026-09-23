// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Number of faces a cube occlusion sample is built from, and the one place the face numbering itself
 * is written down: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z. That is the numbering of the engine's ECubeFace
 * (RHI/Public/RHIDefinitions.h), which the engine's own CalcCubeFaceTransform and this module's
 * FCubeFaceCaptureRig tables both follow, so a face index means the same thing here as it does in UE.
 * It lives here rather than on any one of the classes that need it, because the aggregation, the
 * per-face reduction and the capture rig all index by it and must agree on its length.
 *
 * ECubeFace is never used as a type in this module: every face travels as a plain int32, since nothing
 * here touches an RHI cube texture -- the six captures are independent 2D ones. The correspondence is
 * a convention the compiler does not check, which is why the aggregator and the reduction each validate
 * the index themselves instead of trusting their caller, and why every public @param note spells the
 * numbering out again rather than leaving it to be inferred from the signature.
 */
inline constexpr int32 NumCubeFaces = 6;

/**
 * Size of the unfolded-cube "cross" the debug mask is laid out in, measured in faces. The reduction
 * writes into it, FCubeDepthFaceReduction validates a mask against it, and the on-screen debug draw
 * rules its cell grid by it -- three places that have to agree on the same layout, so the numbers live
 * here rather than in each of them.
 */
inline constexpr int32 CubeCrossColumns = 4;
inline constexpr int32 CubeCrossRows = 3;

/**
 * Result of a cube occlusion sample, incrementally built up one face at a time by FCubeFaceAggregator.
 */
struct OCCLUSIONCHECK_API FCubeOcclusionSample
{
	/** Fraction of texels whose depth is >= SkyDistance (open sky / unoccluded), in [0, 1]. */
	float OpenFraction = 1.0f;

	/**
	 * Per-texel open/occluded visualization, laid out as an unfolded-cube "cross" in a 4-column x
	 * 3-row grid: Top above, Bottom below, and Left/Front/Right/Back across the middle row (in that
	 * order left to right). Unused corner cells are black. Green = open, red = occluded. Empty
	 * unless requested.
	 */
	TArray<FColor> MaskPixels;
	int32 MaskWidth = 0;
	int32 MaskHeight = 0;

	/**
	 * Width in texels a cross mask has for faces of FaceSize. This is the single source of truth for
	 * the cross layout's width: the aggregator allocates MaskPixels against it and the reduction
	 * validates against it separately, so if only one of them changed this formula they would silently
	 * disagree and validation would always fail, leaving the mask never drawn.
	 */
	static constexpr int32 MaskWidthForFaceSize(int32 FaceSize) { return FaceSize * CubeCrossColumns; }

	/** Height in texels a cross mask has for faces of FaceSize. See MaskWidthForFaceSize. */
	static constexpr int32 MaskHeightForFaceSize(int32 FaceSize) { return FaceSize * CubeCrossRows; }

	/**
	 * Whether MaskWidth, MaskHeight and MaskPixels agree with each other. An empty MaskPixels makes
	 * GetData() return null, and a MaskPixels shorter than MaskWidth * MaskHeight makes indexing into it
	 * read past its end, so anything consuming the mask must check this before reading it.
	 */
	bool HasConsistentMask() const
	{
		return MaskWidth > 0 && MaskHeight > 0 && MaskPixels.Num() == MaskWidth * MaskHeight;
	}

	/**
	 * Whether the mask was allocated for the given FaceSize, on top of being internally consistent.
	 * Writing into a mask allocated for a different FaceSize would write out of bounds, so anything
	 * writing into the mask must check this first.
	 */
	bool HasMaskForFaceSize(int32 FaceSize) const
	{
		return MaskWidth == MaskWidthForFaceSize(FaceSize)
			&& MaskHeight == MaskHeightForFaceSize(FaceSize)
			&& HasConsistentMask();
	}

	/** Allocates MaskPixels, MaskWidth and MaskHeight together so the three fields stay in sync. */
	void AllocateMask(int32 FaceSize)
	{
		MaskWidth = MaskWidthForFaceSize(FaceSize);
		MaskHeight = MaskHeightForFaceSize(FaceSize);
		MaskPixels.SetNumZeroed(MaskWidth * MaskHeight);
	}

	/** Clears MaskPixels, MaskWidth and MaskHeight together so the three fields stay in sync. */
	void ResetMask()
	{
		MaskPixels.Reset();
		MaskWidth = 0;
		MaskHeight = 0;
	}
};
