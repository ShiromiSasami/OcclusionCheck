// Copyright Epic Games, Inc. All Rights Reserved.

#include "Shared/OcclusionSmoothing.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers FOcclusionSmoothing::UpdateRatioAndEnclosure, the one piece of logic every occlusion component
 * runs through. It is a pure function, so these need no world, actor or renderer.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOcclusionSmoothingTest, "OcclusionCheck.OcclusionSmoothing",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOcclusionSmoothingTest::RunTest(const FString& Parameters)
{
	constexpr float SampleInterval = 0.2f;
	constexpr float SnapSpeed = 0.0f;      // FInterpTo treats speed 0 as "go straight to the target".
	constexpr float EnclosedThreshold = 0.7f;
	constexpr float OpenThreshold = 0.3f;

	// Snapping keeps these cases about the hysteresis rather than about interpolation timing.
	auto Step = [SampleInterval, SnapSpeed](float RawOcclusion, float EnclosedEdge, float OpenEdge, float& InOutRatio, bool& InOutEnclosed)
	{
		return FOcclusionSmoothing::UpdateRatioAndEnclosure(RawOcclusion, SampleInterval, SnapSpeed, EnclosedEdge, OpenEdge, InOutRatio, InOutEnclosed);
	};

	{
		float Ratio = 0.0f;
		bool bEnclosed = false;

		// Inside the band from the open side: the previous state is held, and no change is reported.
		TestFalse(TEXT("0.5 from open does not flip"), Step(0.5f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("0.5 from open stays open"), bEnclosed);

		// Crossing the upper edge flips to enclosed exactly once.
		TestTrue(TEXT("0.8 flips to enclosed"), Step(0.8f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestTrue(TEXT("0.8 is enclosed"), bEnclosed);
		TestFalse(TEXT("0.8 again reports no change"), Step(0.8f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));

		// Back inside the band from the enclosed side: still enclosed. This is the whole point of the
		// hysteresis -- the same 0.5 reads differently depending on which side it was approached from.
		TestFalse(TEXT("0.5 from enclosed does not flip"), Step(0.5f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestTrue(TEXT("0.5 from enclosed stays enclosed"), bEnclosed);

		// Crossing the lower edge flips back.
		TestTrue(TEXT("0.2 flips to open"), Step(0.2f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("0.2 is open"), bEnclosed);
	}

	{
		// Reversed edges: the thresholds are ordered internally, so this must still behave as hysteresis
		// rather than collapsing into a single threshold that chatters mid-band.
		float Ratio = 0.0f;
		bool bEnclosed = false;

		TestFalse(TEXT("reversed: 0.5 from open does not flip"), Step(0.5f, OpenThreshold, EnclosedThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("reversed: 0.5 from open stays open"), bEnclosed);

		TestTrue(TEXT("reversed: 0.8 flips to enclosed"), Step(0.8f, OpenThreshold, EnclosedThreshold, Ratio, bEnclosed));
		TestFalse(TEXT("reversed: 0.5 from enclosed does not flip"), Step(0.5f, OpenThreshold, EnclosedThreshold, Ratio, bEnclosed));
		TestTrue(TEXT("reversed: 0.5 from enclosed stays enclosed"), bEnclosed);
	}

	{
		// Equal edges leave no band at all, which is a legitimate configuration: the state must still
		// settle rather than report a change on every call at the threshold.
		float Ratio = 0.0f;
		bool bEnclosed = false;

		TestTrue(TEXT("equal edges: at the edge flips to enclosed"), Step(0.5f, 0.5f, 0.5f, Ratio, bEnclosed));
		TestFalse(TEXT("equal edges: staying there reports no change"), Step(0.5f, 0.5f, 0.5f, Ratio, bEnclosed));
	}

	{
		// Smoothing itself: with a finite speed the ratio approaches the target without overshooting it.
		float Ratio = 0.0f;
		bool bEnclosed = false;

		FOcclusionSmoothing::UpdateRatioAndEnclosure(1.0f, SampleInterval, 3.0f, EnclosedThreshold, OpenThreshold, Ratio, bEnclosed);
		TestTrue(TEXT("ratio moves toward the target"), Ratio > 0.0f);
		TestTrue(TEXT("ratio does not overshoot the target"), Ratio <= 1.0f);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
