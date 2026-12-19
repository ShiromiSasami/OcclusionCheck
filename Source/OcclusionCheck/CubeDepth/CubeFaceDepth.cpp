// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "CubeDepth/CubeFaceDepth.h"

void FCubeFaceDepth::CountOpen(
	const float* DepthTexels, int32 FaceSize, float SkyDistance,
	int64& InOutOpenCount, int64& InOutTotalCount)
{
	if (DepthTexels == nullptr || FaceSize <= 0)
	{
		return;
	}

	const int32 TexelCount = FaceSize * FaceSize;
	for (int32 TexelIndex = 0; TexelIndex < TexelCount; ++TexelIndex)
	{
		if (DepthTexels[TexelIndex] >= SkyDistance)
		{
			++InOutOpenCount;
		}
	}
	InOutTotalCount += TexelCount;
}

void FCubeFaceDepth::UpdateDebugMaskFace(
	const float* DepthTexels, int32 FaceSize, int32 FaceIndex,
	float SkyDistance, FCubeOcclusionSample& InOutSample)
{
	// 側面4面はcell+uがforwardをZ軸まわり+90度に倒した向きで揃う。導出はdocs/articles/occlusion.mdを参照。
	static constexpr int32 FaceCellCol[NumCubeFaces] = { 0, 2, 1, 3, 1, 1 };
	static constexpr int32 FaceCellRow[NumCubeFaces] = { 1, 1, 1, 1, 0, 2 };
	static constexpr bool FaceFlipX[NumCubeFaces] = { true, true, true, true, true, true };
	static constexpr bool FaceFlipY[NumCubeFaces] = { false, false, true, false, false, false };
	static constexpr int32 FaceRotateCW[NumCubeFaces] = { 3, 1, 0, 0, 0, 0 };
	static constexpr bool FacePostRotateFlipX[NumCubeFaces] = { true, true, false, true, false, false };
	if (FaceIndex < 0 || FaceIndex >= NumCubeFaces || DepthTexels == nullptr || FaceSize <= 0)
	{
		return;
	}

	if (!InOutSample.HasMaskForFaceSize(FaceSize))
	{
		return;
	}

	const int32 CellCol = FaceCellCol[FaceIndex];
	const int32 CellRow = FaceCellRow[FaceIndex];
	const bool bFlipX = FaceFlipX[FaceIndex];
	const bool bFlipY = FaceFlipY[FaceIndex];
	const int32 RotateCW = FaceRotateCW[FaceIndex];
	const bool bPostRotateFlipX = FacePostRotateFlipX[FaceIndex];

	const int32 TexelCount = FaceSize * FaceSize;
	for (int32 TexelIndex = 0; TexelIndex < TexelCount; ++TexelIndex)
	{
		const bool bOpen = DepthTexels[TexelIndex] >= SkyDistance;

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
