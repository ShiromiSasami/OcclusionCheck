// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Shared/OcclusionSmoothing.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/** ヒステリシスによる遮蔽判定の切替と比率の平滑化を確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOcclusionSmoothingTest, "OcclusionCheck.OcclusionSmoothing",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOcclusionSmoothingTest::RunTest(const FString& Parameters)
{
	constexpr float SampleInterval = 0.2f;
	constexpr float SnapSpeed = 0.0f;
	constexpr float EnclosedThreshold = 0.7f;
	constexpr float OpenThreshold = 0.3f;

	auto Step = [SampleInterval, SnapSpeed](float RawOcclusion, float EnclosedEdge, float OpenEdge, float& InOutRatio, bool& InOutEnclosed)
	{
		return FOcclusionSmoothing::UpdateRatioAndEnclosure(RawOcclusion, SampleInterval, SnapSpeed, EnclosedEdge, OpenEdge, InOutRatio, InOutEnclosed);
	};

	{
		float Ratio = 0.0f;
		bool bEnclosed = false;

		TestFalse(TEXT("0.5 from open does not flip"), Step(0.5f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("0.5 from open stays open"), bEnclosed);

		TestTrue(TEXT("0.8 flips to enclosed"), Step(0.8f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestTrue(TEXT("0.8 is enclosed"), bEnclosed);
		TestFalse(TEXT("0.8 again reports no change"), Step(0.8f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));

		TestFalse(TEXT("0.5 from enclosed does not flip"), Step(0.5f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestTrue(TEXT("0.5 from enclosed stays enclosed"), bEnclosed);

		TestTrue(TEXT("0.2 flips to open"), Step(0.2f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("0.2 is open"), bEnclosed);
	}

	{
		float Ratio = 0.0f;
		bool bEnclosed = false;

		TestFalse(TEXT("reversed: 0.5 from open does not flip"), Step(0.5f, OpenThreshold, EnclosedThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("reversed: 0.5 from open stays open"), bEnclosed);

		TestTrue(TEXT("reversed: 0.8 flips to enclosed"), Step(0.8f, OpenThreshold, EnclosedThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("reversed: 0.5 from enclosed does not flip"), Step(0.5f, OpenThreshold, EnclosedThreshold, Ratio, bEnclosed));
		TestTrue(TEXT("reversed: 0.5 from enclosed stays enclosed"), bEnclosed);
	}

	{
		float Ratio = 0.0f;
		bool bEnclosed = false;

		TestTrue(TEXT("equal edges: at the edge flips to enclosed"), Step(0.5f, 0.5f, 0.5f, Ratio, bEnclosed));
		TestFalse(TEXT("equal edges: staying there reports no change"), Step(0.5f, 0.5f, 0.5f, Ratio, bEnclosed));
	}

	{
		float Ratio = 0.0f;
		bool bEnclosed = false;

		FOcclusionSmoothing::UpdateRatioAndEnclosure(1.0f, SampleInterval, 3.0f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed);
		TestTrue(TEXT("ratio moves toward the target"), Ratio > 0.0f);
		TestTrue(TEXT("ratio does not overshoot the target"), Ratio <= 1.0f);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
