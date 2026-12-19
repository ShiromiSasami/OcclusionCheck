// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/** キューブの面数(6)。面番号は0=+X,1=-X,2=+Y,3=-Y,4=+Z,5=-Zで統一される。 */
inline constexpr int32 NumCubeFaces = 6;

/** 展開図クロス配置の列数・行数(面サイズ基準)。 */
inline constexpr int32 CubeCrossColumns = 4;
inline constexpr int32 CubeCrossRows = 3;

/** キューブ6面から段階的に構築される遮蔽サンプルの結果。 */
struct OCCLUSIONCHECK_API FCubeOcclusionSample
{
	/** 深度がSkyDistance以上(開放)のテクセル比率、範囲は[0, 1]。 */
	float OpenFraction = 1.0f;

	/** 展開図クロス配置(4列x3行)の開放/遮蔽可視化ピクセル配列。 */
	TArray<FColor> MaskPixels;
	int32 MaskWidth = 0;
	int32 MaskHeight = 0;

	/** FaceSize時のクロスマスク幅(テクセル)を返す。 */
	static constexpr int32 MaskWidthForFaceSize(int32 FaceSize) { return FaceSize * CubeCrossColumns; }

	/** FaceSize時のクロスマスク高さ(テクセル)を返す。 */
	static constexpr int32 MaskHeightForFaceSize(int32 FaceSize) { return FaceSize * CubeCrossRows; }

	/** MaskWidth・MaskHeight・MaskPixelsの長さが整合しているか判定する。 */
	bool HasConsistentMask() const
	{
		return MaskWidth > 0 && MaskHeight > 0 && MaskPixels.Num() == MaskWidth * MaskHeight;
	}

	/** 指定FaceSize用にマスクが確保済みか、整合性も含めて判定する。 */
	bool HasMaskForFaceSize(int32 FaceSize) const
	{
		return MaskWidth == MaskWidthForFaceSize(FaceSize)
			&& MaskHeight == MaskHeightForFaceSize(FaceSize)
			&& HasConsistentMask();
	}

	/** FaceSize分のMaskPixels・MaskWidth・MaskHeightを確保する。 */
	void AllocateMask(int32 FaceSize)
	{
		MaskWidth = MaskWidthForFaceSize(FaceSize);
		MaskHeight = MaskHeightForFaceSize(FaceSize);
		MaskPixels.SetNumZeroed(MaskWidth * MaskHeight);
	}

	/** MaskPixels・MaskWidth・MaskHeightをまとめて空にする。 */
	void ResetMask()
	{
		MaskPixels.Reset();
		MaskWidth = 0;
		MaskHeight = 0;
	}
};
