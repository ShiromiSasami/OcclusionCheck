// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeFaceAggregator.h"
#include "CubeDepth/CubeOcclusionSample.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** A face of uniform depth, so a test only has to say "open" or "occluded". */
	TArray<float> MakeFace(int32 FaceSize, float Depth)
	{
		TArray<float> Texels;
		Texels.Init(Depth, FaceSize * FaceSize);
		return Texels;
	}
}

/**
 * Covers the depth-texel to open-fraction reduction shared by the capture and bake paths
 * (FCubeFaceAggregator on top of FCubeDepthFaceReduction). SubmitFace takes a raw float array, so these
 * need no render target, world or GPU.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCubeFaceAggregatorTest, "OcclusionCheck.CubeFaceAggregator",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCubeFaceAggregatorTest::RunTest(const FString& Parameters)
{
	constexpr int32 FaceSize = 2;
	constexpr float SkyDistance = 1000.0f;
	constexpr float Tolerance = UE_KINDA_SMALL_NUMBER;

	const TArray<float> OpenFace = MakeFace(FaceSize, SkyDistance);      // exactly at the threshold counts as open
	const TArray<float> OccludedFace = MakeFace(FaceSize, 10.0f);

	{
		// A fresh aggregator seeds every face as open, so one occluded face costs exactly one sixth.
		FCubeFaceAggregator Aggregator;
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("one occluded face leaves 5/6 open"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 5.0f / 6.0f, Tolerance));

		// Re-submitting the same face replaces its contribution instead of accumulating it.
		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("resubmitting a face replaces it"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 1.0f, Tolerance));
	}

	{
		// All six occluded is the fully enclosed case.
		FCubeFaceAggregator Aggregator;
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, FaceIndex, SkyDistance, /*bBuildMask=*/false);
		}
		TestTrue(TEXT("all faces occluded reads as fully enclosed"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 0.0f, Tolerance));
	}

	{
		// A partly open face contributes its own texel ratio, not a whole face.
		TArray<float> HalfOpenFace = MakeFace(FaceSize, 10.0f);
		HalfOpenFace[0] = SkyDistance;
		HalfOpenFace[1] = SkyDistance;

		FCubeFaceAggregator Aggregator;
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, FaceIndex, SkyDistance, /*bBuildMask=*/false);
		}
		Aggregator.SubmitFace(HalfOpenFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);

		// 2 open texels out of 24 across the whole cube.
		TestTrue(TEXT("a half open face contributes texel-wise"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 2.0f / 24.0f, Tolerance));
	}

	{
		// A FaceSize change must reset the counts and the mask rather than mixing sizes: the mask is laid
		// out from FaceSize, so reusing a buffer sized for the old one would be an out-of-bounds write.
		FCubeFaceAggregator Aggregator;
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/true);

		constexpr int32 LargerFaceSize = 4;
		const TArray<float> LargerOccludedFace = MakeFace(LargerFaceSize, 10.0f);
		Aggregator.SubmitFace(LargerOccludedFace.GetData(), LargerFaceSize, 0, SkyDistance, /*bBuildMask=*/true);

		const FCubeOcclusionSample& Sample = Aggregator.GetSample();
		TestEqual(TEXT("mask width follows the new face size"), Sample.MaskWidth, LargerFaceSize * CubeCrossColumns);
		TestEqual(TEXT("mask height follows the new face size"), Sample.MaskHeight, LargerFaceSize * CubeCrossRows);
		TestEqual(TEXT("mask pixel count matches its dimensions"), Sample.MaskPixels.Num(), Sample.MaskWidth * Sample.MaskHeight);
		TestTrue(TEXT("counts were reseeded at the new size"), FMath::IsNearlyEqual(Sample.OpenFraction, 5.0f / 6.0f, Tolerance));
	}

	{
		// The mask marks occluded texels red. Face 0 (+X) occupies column 0 of the middle row of the
		// unfolded 4x3 cross, so its cell starts at (0, FaceSize).
		FCubeFaceAggregator Aggregator;
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/true);

		const FCubeOcclusionSample& Sample = Aggregator.GetSample();
		const int32 CellPixelIndex = FaceSize * Sample.MaskWidth; // (x = 0, y = FaceSize)
		TestEqual(TEXT("an occluded texel is red in the mask"), Sample.MaskPixels[CellPixelIndex], FColor::Red);

		// Cells no face maps to stay at the zeroed default rather than being colored.
		TestEqual(TEXT("an unused corner cell stays black"), Sample.MaskPixels[0], FColor(0, 0, 0, 0));
	}

	{
		// An out-of-range face index is rejected instead of indexing the fixed-size per-face count arrays
		// (and FCubeDepthFaceReduction's orientation tables) past their end. The aggregate has to survive
		// untouched: the counts are members, so a stray write would corrupt a neighbouring face's totals
		// rather than fail visibly.
		FCubeFaceAggregator Aggregator;
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, FaceIndex, SkyDistance, /*bBuildMask=*/false);
		}
		TestTrue(TEXT("baseline is fully enclosed"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 0.0f, Tolerance));

		// Both edges of the valid range, plus a value far outside it.
		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, NumCubeFaces, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, -1, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, 1000, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("out-of-range faces leave the aggregate untouched"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 0.0f, Tolerance));

		// A valid face still lands afterwards, so the guard rejects rather than latching the whole object off.
		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("a valid face still applies after a rejected one"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 1.0f / 6.0f, Tolerance));
	}

	{
		// A face carrying no texels must be rejected, not reduced to 0/0: SubmitFace assigns the returned
		// counts unconditionally, so letting one through would overwrite that face's "unsampled = open"
		// seed and drop it out of the aggregate instead of leaving it open.
		FCubeFaceAggregator Aggregator;
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("baseline is 5/6 open"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 5.0f / 6.0f, Tolerance));

		// No data, no size, and a negative size (which squares back into a positive texel count).
		Aggregator.SubmitFace(nullptr, FaceSize, 1, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), 0, 2, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), -FaceSize, 3, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("faces without texels leave the aggregate untouched"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 5.0f / 6.0f, Tolerance));

		// The guard rejects the submission rather than latching the aggregator off.
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 1, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("a valid face still applies afterwards"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 4.0f / 6.0f, Tolerance));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
