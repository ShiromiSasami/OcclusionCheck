// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeDepthFaceReduction.h"

void FCubeDepthFaceReduction::ReduceFace(
	const float* DepthTexels, int32 FaceSize, int32 FaceIndex,
	float SkyDistance, bool bBuildMask,
	FCubeOcclusionSample& InOutSample, int64& InOutOpenCount, int64& InOutTotalCount)
{
	// The six tables below are not free parameters: each one is a consequence of the orientation the
	// capture rig gave that face. FCubeFaceCaptureRig's GFaceForward / GFaceUp decide where a face looks
	// and which world direction ends up at the top of its image, and those match the engine's own
	// convention in CalcCubeFaceTransform (Renderer/Private/SceneCaptureRendering.cpp). Four faces are
	// captured with up = +Y; the engine overrides it to -Z for +Y and +Z for -Y, because an up vector
	// parallel to the view direction cannot define a basis. That override is the whole reason FaceFlipY
	// below is true for face 2 alone: its image arrives with world-down at the top. Change the rig's up
	// vectors and every table here has to be re-derived -- nothing at runtime will tell you, since the
	// open/occluded counts are tallied independently of the mask.
	//
	// Cross layout: col,row per FaceIndex (0=+X Left,1=-X Right,2=+Y Front,3=-Y Back,4=+Z Top,5=-Z Bottom)
	static constexpr int32 FaceCellCol[NumCubeFaces] = { 0, 2, 1, 3, 1, 1 };
	static constexpr int32 FaceCellRow[NumCubeFaces] = { 1, 1, 1, 1, 0, 2 };
	static constexpr bool FaceFlipX[NumCubeFaces] = { true, true, true, true, true, true };
	// Front (+Y) is the one face whose rows arrive bottom-up relative to the rest of the cross, so it
	// needs a vertical mirror on top of the shared X-flip; without it that cell reads upside down.
	static constexpr bool FaceFlipY[NumCubeFaces] = { false, false, true, false, false, false };
	// Additional per-face clockwise quarter-turns (0-3) applied after the X-flip, for faces
	// whose orientation is correct but hard to read at native rotation (Left/Right).
	static constexpr int32 FaceRotateCW[NumCubeFaces] = { 3, 1, 0, 0, 0, 0 };
	// Applied after RotateCW, in the already-rotated cell-local space. Set for Left (+X), Right (-X)
	// and Back (-Y). Left and Right carry it on top of their quarter-turn; Back has no rotation, so
	// there it is a plain horizontal mirror, which the "extra mirror on top of the turn" reading does
	// not account for. Whether Back's entry is deliberate has not been checked against a rendered mask
	// -- the tests below pin which cell a face fills and that no two faces share one, not the handedness
	// inside a cell, so a wrong entry here draws that cell mirrored and still passes. Tracked in TODO.md.
	static constexpr bool FacePostRotateFlipX[NumCubeFaces] = { true, true, false, true, false, false };
	// Guarded independently of FCubeFaceAggregator, which is the usual caller: this is public API and
	// the six tables above are indexed by FaceIndex with nothing else standing between an out-of-range
	// value and a read past their end. DepthTexels and FaceSize are checked here too -- the texel loop
	// dereferences the pointer TexelCount times, and TexelCount is FaceSize * FaceSize, which turns a
	// negative size back into a positive count. The counts are left untouched, matching the caller's
	// contract that a face which wasn't reduced keeps whatever value it already had.
	if (FaceIndex < 0 || FaceIndex >= NumCubeFaces || DepthTexels == nullptr || FaceSize <= 0)
	{
		return;
	}

	const int32 CellCol = FaceCellCol[FaceIndex];
	const int32 CellRow = FaceCellRow[FaceIndex];
	const bool bFlipX = FaceFlipX[FaceIndex];
	const bool bFlipY = FaceFlipY[FaceIndex];
	const int32 RotateCW = FaceRotateCW[FaceIndex];
	const bool bPostRotateFlipX = FacePostRotateFlipX[FaceIndex];

	// Verified once here rather than trusting the caller per texel: the mask index below is computed
	// from FaceSize, so writing into a mask sized for a different FaceSize would run off the end of
	// the array (TArray::operator[] does not range-check in Shipping). The cross layout the check is
	// against lives on FCubeOcclusionSample, so the side that allocates the mask and the side that
	// validates it cannot drift apart.
	const bool bWriteMask = bBuildMask && InOutSample.HasMaskForFaceSize(FaceSize);

	const int32 TexelCount = FaceSize * FaceSize;
	for (int32 TexelIndex = 0; TexelIndex < TexelCount; ++TexelIndex)
	{
		// This threshold is not redundant with the capture's MaxViewDistanceOverride, even though the
		// caller feeds both from the same SkyDistance. That one truncates the frustum used for culling,
		// which is tested against primitive *bounds*: a primitive whose bounds reach inside the
		// truncated frustum is kept and drawn in full, including the parts of it that lie beyond
		// SkyDistance. One large floor or wall mesh running from underfoot to the horizon is drawn
		// whole, and its far texels carry a real, finite depth. Only a per-texel comparison can call
		// those open; "was anything drawn here?" would count them as occluders and read an outdoor
		// horizon as enclosed. Whether that happens at all depends on how the level's geometry is
		// chunked into primitives, which is not something this module can control -- the threshold is
		// what makes the result independent of it.
		const bool bOpen = DepthTexels[TexelIndex] >= SkyDistance;
		if (bOpen)
		{
			++InOutOpenCount;
		}

		if (bWriteMask)
		{
			const int32 LocalX = TexelIndex % FaceSize;
			const int32 LocalY = TexelIndex / FaceSize;
			const int32 FlippedX = bFlipX ? (FaceSize - 1 - LocalX) : LocalX;
			const int32 FlippedY = bFlipY ? (FaceSize - 1 - LocalY) : LocalY;

			int32 RotatedX = FlippedX;
			int32 RotatedY = FlippedY;
			for (int32 Turn = 0; Turn < RotateCW; ++Turn)
			{
				const int32 PrevX = RotatedX;
				const int32 PrevY = RotatedY;
				RotatedX = FaceSize - 1 - PrevY;
				RotatedY = PrevX;
			}

			const int32 FinalX = bPostRotateFlipX ? (FaceSize - 1 - RotatedX) : RotatedX;
			const int32 FinalY = RotatedY;

			const int32 MaskX = CellCol * FaceSize + FinalX;
			const int32 MaskY = CellRow * FaceSize + FinalY;
			InOutSample.MaskPixels[MaskY * InOutSample.MaskWidth + MaskX] = bOpen ? FColor::Green : FColor::Red;
		}
	}
	InOutTotalCount += TexelCount;
}
