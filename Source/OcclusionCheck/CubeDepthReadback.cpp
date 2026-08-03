// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepthReadback.h"
#include "Engine/TextureRenderTargetCube.h"
#include "TextureResource.h"

FCubeOcclusionSample FCubeDepthReadback::Sample(UTextureRenderTargetCube* DepthTarget, float SkyDistance, bool bBuildMask)
{
	FCubeOcclusionSample Result;

	if (DepthTarget == nullptr)
	{
		return Result;
	}

	FTextureRenderTargetResource* RTResource = DepthTarget->GameThread_GetRenderTargetResource();
	if (RTResource == nullptr)
	{
		return Result;
	}

	int64 OpenTexelCount = 0;
	int64 TotalTexelCount = 0;
	int32 FaceSize = 0;

	for (int32 FaceIndex = 0; FaceIndex < CubeFace_MAX; ++FaceIndex)
	{
		TArray<FLinearColor> FaceDepth;
		// RCM_MinMax reads raw values without remapping to [0,1], required for world-unit depth.
		RTResource->ReadLinearColorPixels(FaceDepth, FReadSurfaceDataFlags(RCM_MinMax, static_cast<ECubeFace>(FaceIndex)));

		if (bBuildMask && FaceIndex == 0)
		{
			FaceSize = FMath::RoundToInt(FMath::Sqrt(static_cast<float>(FaceDepth.Num())));
			Result.MaskWidth = FaceSize * 4;
			Result.MaskHeight = FaceSize * 3;
			Result.MaskPixels.SetNumZeroed(Result.MaskWidth * Result.MaskHeight);
		}

		// Cross layout: col,row per FaceIndex (0=+X Left,1=-X Right,2=+Y Front,3=-Y Back,4=+Z Top,5=-Z Bottom)
		static constexpr int32 FaceCellCol[6] = { 0, 2, 1, 3, 1, 1 };
		static constexpr int32 FaceCellRow[6] = { 1, 1, 1, 1, 0, 2 };
		static constexpr bool FaceFlipX[6] = { true, true, true, true, true, true };
		// Additional per-face clockwise quarter-turns (0-3) applied after the X-flip, for faces
		// whose orientation is correct but hard to read at native rotation (Left/Right).
		static constexpr int32 FaceRotateCW[6] = { 3, 1, 0, 0, 0, 0 };
		// Applied after RotateCW, in the already-rotated cell-local space. Left/Right need an extra
		// horizontal mirror on top of their rotation for correct readability; other faces don't.
		static constexpr bool FacePostRotateFlipX[6] = { true, true, false, true, false, false };
		const int32 CellCol = FaceCellCol[FaceIndex];
		const int32 CellRow = FaceCellRow[FaceIndex];
		const bool bFlipX = FaceFlipX[FaceIndex];
		const int32 RotateCW = FaceRotateCW[FaceIndex];
		const bool bPostRotateFlipX = FacePostRotateFlipX[FaceIndex];

		for (int32 TexelIndex = 0; TexelIndex < FaceDepth.Num(); ++TexelIndex)
		{
			const bool bOpen = FaceDepth[TexelIndex].R >= SkyDistance;
			if (bOpen)
			{
				++OpenTexelCount;
			}

			if (bBuildMask && FaceSize > 0)
			{
				const int32 LocalX = TexelIndex % FaceSize;
				const int32 LocalY = TexelIndex / FaceSize;
				const int32 FlippedX = bFlipX ? (FaceSize - 1 - LocalX) : LocalX;
				const int32 FlippedY = LocalY;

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
				Result.MaskPixels[MaskY * Result.MaskWidth + MaskX] = bOpen ? FColor::Green : FColor::Red;
			}
		}
		TotalTexelCount += FaceDepth.Num();
	}

	Result.OpenFraction = (TotalTexelCount > 0) ? static_cast<float>(OpenTexelCount) / static_cast<float>(TotalTexelCount) : 1.0f;
	return Result;
}
