// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeDepthFaceReduction.h"
#include "CubeDepth/CubeOcclusionSample.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** A mask sized and zeroed the way FCubeFaceAggregator::EnsureInitialized sizes it. */
	FCubeOcclusionSample MakeMask(int32 FaceSize)
	{
		FCubeOcclusionSample Sample;
		Sample.MaskWidth = FaceSize * CubeCrossColumns;
		Sample.MaskHeight = FaceSize * CubeCrossRows;
		Sample.MaskPixels.SetNumZeroed(Sample.MaskWidth * Sample.MaskHeight);
		return Sample;
	}

	/** Number of pixels of Sample's mask that fall inside cross cell (Col, Row) and were written. */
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

/**
 * Covers the debug-mask half of FCubeDepthFaceReduction: the six orientation tables that place each
 * face into the unfolded-cube cross. OcclusionCheck.CubeFaceAggregator exercises the counting half but
 * always with bBuildMask = false, so nothing reaches these tables today.
 *
 * The tables are worth pinning for the same reason FCubeFaceCaptureRig's orientations are: a slipped
 * index or sign does not fail anything. The captures still render, the occlusion ratio is still right
 * (it is counted independently of the mask), and only the debug image is quietly wrong -- which is the
 * one thing a person reaches for when the ratio looks suspicious.
 *
 * These assert the structural invariants (each face lands wholly inside one cell, faces do not share
 * cells, every texel is placed) rather than restating the tables, so a deliberate re-orientation of a
 * face stays free while a slip that overlaps or truncates a face fails. Pure math over float arrays:
 * no world, render target or GPU.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCubeDepthFaceReductionTest, "OcclusionCheck.CubeDepthFaceReduction",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCubeDepthFaceReductionTest::RunTest(const FString& Parameters)
{
	constexpr int32 FaceSize = 4;
	constexpr int32 TexelCount = FaceSize * FaceSize;
	constexpr float SkyDistance = 1000.0f;

	TArray<float> OpenTexels;
	OpenTexels.Init(SkyDistance, TexelCount);          // exactly at the threshold counts as open
	TArray<float> OccludedTexels;
	OccludedTexels.Init(10.0f, TexelCount);

	// Which cross cell each face claimed, as a flat cell index (Row * CubeCrossColumns + Col).
	int32 CellOfFace[NumCubeFaces];

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		FCubeOcclusionSample Sample = MakeMask(FaceSize);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeDepthFaceReduction::ReduceFace(OpenTexels.GetData(), FaceSize, FaceIndex, SkyDistance,
			/*bBuildMask=*/true, Sample, OpenCount, TotalCount);

		TestEqual(*FString::Printf(TEXT("face %d counts every texel as open"), FaceIndex), OpenCount, static_cast<int64>(TexelCount));
		TestEqual(*FString::Printf(TEXT("face %d totals every texel"), FaceIndex), TotalCount, static_cast<int64>(TexelCount));

		// One face writes exactly one cell's worth of pixels. Fewer would mean the flip/rotate chain
		// collapsed two source texels onto one destination; more would mean it escaped its cell.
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

		// Combined with the count above, a fully written cell means the face landed inside cell bounds
		// rather than straddling two of them.
		TestTrue(*FString::Printf(TEXT("face %d fills a single cross cell"), FaceIndex), CellOfFace[FaceIndex] != INDEX_NONE);
	}

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		for (int32 OtherIndex = FaceIndex + 1; OtherIndex < NumCubeFaces; ++OtherIndex)
		{
			// Two faces sharing a cell means one overwrites the other in the real mask, and the cross
			// shows five faces with one of them repeated.
			TestTrue(*FString::Printf(TEXT("faces %d and %d claim different cells"), FaceIndex, OtherIndex),
				CellOfFace[FaceIndex] != CellOfFace[OtherIndex]);
		}
	}

	{
		// Open reads green and occluded reads red; the counting half agrees with what is drawn.
		FCubeOcclusionSample Sample = MakeMask(FaceSize);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeDepthFaceReduction::ReduceFace(OccludedTexels.GetData(), FaceSize, 0, SkyDistance,
			/*bBuildMask=*/true, Sample, OpenCount, TotalCount);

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
		// A mask that is not the FaceSize*4 x FaceSize*3 cross is left alone: the destination index is
		// computed from FaceSize, so writing into a mask laid out for another size would run off its end.
		// The counts still run, matching the aggregator's contract that a face always reports its texels.
		FCubeOcclusionSample Sample = MakeMask(FaceSize + 1);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeDepthFaceReduction::ReduceFace(OpenTexels.GetData(), FaceSize, 0, SkyDistance,
			/*bBuildMask=*/true, Sample, OpenCount, TotalCount);

		TestEqual(TEXT("a mismatched mask is left untouched"), CountWritten(Sample), 0);
		TestEqual(TEXT("a mismatched mask does not stop the counting"), TotalCount, static_cast<int64>(TexelCount));
	}

	{
		// bBuildMask = false is the path every non-debug capture takes, so it must not touch the mask
		// even when one happens to be sized and attached.
		FCubeOcclusionSample Sample = MakeMask(FaceSize);
		int64 OpenCount = 0;
		int64 TotalCount = 0;
		FCubeDepthFaceReduction::ReduceFace(OpenTexels.GetData(), FaceSize, 0, SkyDistance,
			/*bBuildMask=*/false, Sample, OpenCount, TotalCount);

		TestEqual(TEXT("bBuildMask = false writes no pixels"), CountWritten(Sample), 0);
		TestEqual(TEXT("bBuildMask = false still counts"), OpenCount, static_cast<int64>(TexelCount));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
