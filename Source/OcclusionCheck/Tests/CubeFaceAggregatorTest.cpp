// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "CubeDepth/CubeFaceAggregator.h"
#include "CubeDepth/CubeOcclusionSample.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** 指定した深度で均一に埋めた1面分のテクセル配列を生成する。 */
	TArray<float> MakeFace(int32 FaceSize, float Depth)
	{
		TArray<float> Texels;
		Texels.Init(Depth, FaceSize * FaceSize);
		return Texels;
	}
}

/** 面の集約・再送・サイズ変更・不正インデックスの防御を確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCubeFaceAggregatorTest, "OcclusionCheck.CubeFaceAggregator",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCubeFaceAggregatorTest::RunTest(const FString& Parameters)
{
	constexpr int32 FaceSize = 2;
	constexpr float SkyDistance = 1000.0f;
	constexpr float Tolerance = UE_KINDA_SMALL_NUMBER;

	const TArray<float> OpenFace = MakeFace(FaceSize, SkyDistance);
	const TArray<float> OccludedFace = MakeFace(FaceSize, 10.0f);

	{
		FCubeFaceAggregator Aggregator;
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("one occluded face leaves 5/6 open"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 5.0f / 6.0f, Tolerance));

		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("resubmitting a face replaces it"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 1.0f, Tolerance));
	}

	{
		FCubeFaceAggregator Aggregator;
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, FaceIndex, SkyDistance, /*bBuildMask=*/false);
		}
		TestTrue(TEXT("all faces occluded reads as fully enclosed"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 0.0f, Tolerance));
	}

	{
		TArray<float> HalfOpenFace = MakeFace(FaceSize, 10.0f);
		HalfOpenFace[0] = SkyDistance;
		HalfOpenFace[1] = SkyDistance;

		FCubeFaceAggregator Aggregator;
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, FaceIndex, SkyDistance, /*bBuildMask=*/false);
		}
		Aggregator.SubmitFace(HalfOpenFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);

		TestTrue(TEXT("a half open face contributes texel-wise"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 2.0f / 24.0f, Tolerance));
	}

	{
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
		FCubeFaceAggregator Aggregator;
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/true);

		const FCubeOcclusionSample& Sample = Aggregator.GetSample();
		const int32 CellPixelIndex = FaceSize * Sample.MaskWidth;
		TestEqual(TEXT("an occluded texel is red in the mask"), Sample.MaskPixels[CellPixelIndex], FColor::Red);

		TestEqual(TEXT("an unused corner cell stays black"), Sample.MaskPixels[0], FColor(0, 0, 0, 0));
	}

	{
		FCubeFaceAggregator Aggregator;
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, FaceIndex, SkyDistance, /*bBuildMask=*/false);
		}
		TestTrue(TEXT("baseline is fully enclosed"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 0.0f, Tolerance));

		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, NumCubeFaces, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, -1, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, 1000, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("out-of-range faces leave the aggregate untouched"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 0.0f, Tolerance));

		Aggregator.SubmitFace(OpenFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("a valid face still applies after a rejected one"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 1.0f / 6.0f, Tolerance));
	}

	{
		FCubeFaceAggregator Aggregator;
		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 0, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("baseline is 5/6 open"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 5.0f / 6.0f, Tolerance));

		Aggregator.SubmitFace(nullptr, FaceSize, 1, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), 0, 2, SkyDistance, /*bBuildMask=*/false);
		Aggregator.SubmitFace(OpenFace.GetData(), -FaceSize, 3, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("faces without texels leave the aggregate untouched"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 5.0f / 6.0f, Tolerance));

		Aggregator.SubmitFace(OccludedFace.GetData(), FaceSize, 1, SkyDistance, /*bBuildMask=*/false);
		TestTrue(TEXT("a valid face still applies afterwards"), FMath::IsNearlyEqual(Aggregator.GetSample().OpenFraction, 4.0f / 6.0f, Tolerance));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
