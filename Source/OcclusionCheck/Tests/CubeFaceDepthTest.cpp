// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "CubeDepth/CubeFaceDepth.h"
#include "CubeDepth/CubeOcclusionSample.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** 十字レイアウト分のゼロ初期化済みマスクを生成する。 */
	FCubeOcclusionSample MakeMask(int32 FaceSize)
	{
		FCubeOcclusionSample Sample;
		Sample.MaskWidth = FaceSize * CubeCrossColumns;
		Sample.MaskHeight = FaceSize * CubeCrossRows;
		Sample.MaskPixels.SetNumZeroed(Sample.MaskWidth * Sample.MaskHeight);
		return Sample;
	}

	/** 指定した十字セル内で書き込まれた画素数を数える。 */
	int32 CountWrittenInCell(const FCubeOcclusionSample& Sample, int32 FaceSize, int32 Col, int32 Row)
	{
		int32 Count = 0;
		for (int32 Y = Row * FaceSize; Y < (Row + 1) * FaceSize; ++Y)
		{
			for (int32 X = Col * FaceSize; X < (Col + 1) * FaceSize; ++X)
			{
				if (Sample.MaskPixels[Y * Sample.MaskWidth + X].A != 0)
				{
					++Count;
				}
			}
		}
		return Count;
	}

	/** マスク全体で書き込まれた画素数を数える。 */
	int32 CountWritten(const FCubeOcclusionSample& Sample)
	{
		int32 Count = 0;
		for (const FColor& Pixel : Sample.MaskPixels)
		{
			if (Pixel.A != 0)
			{
				++Count;
			}
		}
		return Count;
	}
}

/** 各面のデプス縮約が開放/遮蔽色とマスク配置を正しく反映することを確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCubeFaceDepthTest, "OcclusionCheck.CubeFaceDepth",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCubeFaceDepthTest::RunTest(const FString& Parameters)
{
	constexpr int32 FaceSize = 4;
	constexpr int32 TexelCount = FaceSize * FaceSize;
	constexpr float SkyDistance = 1000.0f;

	TArray<float> OpenTexels;
	OpenTexels.Init(SkyDistance, TexelCount);
	TArray<float> OccludedTexels;
	OccludedTexels.Init(10.0f, TexelCount);

	int32 CellOfFace[NumCubeFaces];

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		FCubeOcclusionSample Sample = MakeMask(FaceSize);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeFaceDepth::CountOpen(OpenTexels.GetData(), FaceSize, SkyDistance, OpenCount, TotalCount);
		FCubeFaceDepth::UpdateDebugMaskFace(OpenTexels.GetData(), FaceSize, FaceIndex, SkyDistance, Sample);

		TestEqual(*FString::Printf(TEXT("face %d counts every texel as open"), FaceIndex), OpenCount, static_cast<int64>(TexelCount));
		TestEqual(*FString::Printf(TEXT("face %d totals every texel"), FaceIndex), TotalCount, static_cast<int64>(TexelCount));

		TestEqual(*FString::Printf(TEXT("face %d writes exactly one cell's worth of pixels"), FaceIndex),
			CountWritten(Sample), TexelCount);

		CellOfFace[FaceIndex] = INDEX_NONE;
		for (int32 Row = 0; Row < CubeCrossRows; ++Row)
		{
			for (int32 Col = 0; Col < CubeCrossColumns; ++Col)
			{
				if (CountWrittenInCell(Sample, FaceSize, Col, Row) == TexelCount)
				{
					CellOfFace[FaceIndex] = Row * CubeCrossColumns + Col;
				}
			}
		}

		TestTrue(*FString::Printf(TEXT("face %d fills a single cross cell"), FaceIndex), CellOfFace[FaceIndex] != INDEX_NONE);
	}

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		for (int32 OtherIndex = FaceIndex + 1; OtherIndex < NumCubeFaces; ++OtherIndex)
		{
			TestTrue(*FString::Printf(TEXT("faces %d and %d claim different cells"), FaceIndex, OtherIndex),
				CellOfFace[FaceIndex] != CellOfFace[OtherIndex]);
		}
	}

	{
		FCubeOcclusionSample Sample = MakeMask(FaceSize);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeFaceDepth::CountOpen(OccludedTexels.GetData(), FaceSize, SkyDistance, OpenCount, TotalCount);
		FCubeFaceDepth::UpdateDebugMaskFace(OccludedTexels.GetData(), FaceSize, 0, SkyDistance, Sample);

		TestEqual(TEXT("an occluded face counts no open texels"), OpenCount, static_cast<int64>(0));

		int32 RedCount = 0;
		int32 GreenCount = 0;
		for (const FColor& Pixel : Sample.MaskPixels)
		{
			RedCount += (Pixel == FColor::Red) ? 1 : 0;
			GreenCount += (Pixel == FColor::Green) ? 1 : 0;
		}
		TestEqual(TEXT("an occluded face draws red"), RedCount, TexelCount);
		TestEqual(TEXT("an occluded face draws no green"), GreenCount, 0);
	}

	{
		FCubeOcclusionSample Sample = MakeMask(FaceSize + 1);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeFaceDepth::CountOpen(OpenTexels.GetData(), FaceSize, SkyDistance, OpenCount, TotalCount);
		FCubeFaceDepth::UpdateDebugMaskFace(OpenTexels.GetData(), FaceSize, 0, SkyDistance, Sample);

		TestEqual(TEXT("a mismatched mask is left untouched"), CountWritten(Sample), 0);
		TestEqual(TEXT("counting is unaffected by the mask being unusable"), TotalCount, static_cast<int64>(TexelCount));
	}

	{
		FCubeOcclusionSample Sample = MakeMask(FaceSize);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeFaceDepth::CountOpen(OpenTexels.GetData(), FaceSize, SkyDistance, OpenCount, TotalCount);

		TestEqual(TEXT("CountOpen alone writes no pixels"), CountWritten(Sample), 0);
		TestEqual(TEXT("CountOpen alone still counts"), OpenCount, static_cast<int64>(TexelCount));
	}

	{
		static constexpr int32 ProbeLocalX = 1;
		static constexpr int32 ProbeLocalY = 0;
		static constexpr int32 ExpectedMaskX[NumCubeFaces] = { 3, 8, 6, 13, 6, 6 };
		static constexpr int32 ExpectedMaskY[NumCubeFaces] = { 5, 6, 7, 4, 0, 8 };

		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			TArray<float> ProbeTexels;
			ProbeTexels.Init(SkyDistance, TexelCount);
			ProbeTexels[ProbeLocalY * FaceSize + ProbeLocalX] = 10.0f;

			FCubeOcclusionSample Sample = MakeMask(FaceSize);
			FCubeFaceDepth::UpdateDebugMaskFace(ProbeTexels.GetData(), FaceSize, FaceIndex, SkyDistance, Sample);

			int32 RedX = INDEX_NONE;
			int32 RedY = INDEX_NONE;
			int32 RedCount = 0;
			for (int32 MaskY = 0; MaskY < Sample.MaskHeight; ++MaskY)
			{
				for (int32 MaskX = 0; MaskX < Sample.MaskWidth; ++MaskX)
				{
					if (Sample.MaskPixels[MaskY * Sample.MaskWidth + MaskX] == FColor::Red)
					{
						RedX = MaskX;
						RedY = MaskY;
						++RedCount;
					}
				}
			}

			TestEqual(*FString::Printf(TEXT("face %d marks exactly one occluded pixel"), FaceIndex), RedCount, 1);
			TestEqual(*FString::Printf(TEXT("face %d places the occluded texel at the expected mask column"), FaceIndex), RedX, ExpectedMaskX[FaceIndex]);
			TestEqual(*FString::Printf(TEXT("face %d places the occluded texel at the expected mask row"), FaceIndex), RedY, ExpectedMaskY[FaceIndex]);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
