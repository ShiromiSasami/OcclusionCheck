// Copyright Epic Games, Inc. All Rights Reserved.

#include "Probe/VoxelLayerExtent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers VoxelLayerExtent::ComputeVoxelCount and HasFullVoxelData. This predicate stands right in
 * front of engine functions -- SampleIndirectionTexture() and FilteredVolumeLookup() -- that do no
 * bounds checking at all, so loosening it lets Shipping builds read past the end of an array.
 * Falling back to a plain int32 product for the voxel count would still light normal, already-built
 * levels correctly; the regression only shows up on huge brick dimensions, where the wrapped int32
 * value can happen to match the buffer length and slip the check through undetected. Likewise,
 * relaxing the exact-size "==" comparison in HasFullVoxelData to ">=" would still pass on ordinary
 * levels while letting an unrelated, coincidentally larger buffer through.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLayerExtentTest, "OcclusionCheck.VoxelLayerExtent",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLayerExtentTest::RunTest(const FString& Parameters)
{
	{
		// A normal, well within range product is returned as-is.
		const int64 Result = VoxelLayerExtent::ComputeVoxelCount(FIntVector(2, 3, 4));
		TestTrue(TEXT("a small voxel count is the plain product"), Result == 24);
	}

	{
		// The raw int32 product of (46341, 46341, 1) is 2147488281, which overflows int32 and would
		// wrap to a negative number if computed without a wider accumulator. The count must be
		// computed in 64bit and come out positive.
		const int64 Result = VoxelLayerExtent::ComputeVoxelCount(FIntVector(46341, 46341, 1));
		TestTrue(TEXT("a voxel count past int32 is computed in 64bit instead of wrapping"), Result == 2147488281LL);
		TestTrue(TEXT("the 64bit voxel count is positive, not a wrapped negative value"), Result > 0);
	}

	{
		// All three axes large: 2048^3 = 2^33, which also cannot be represented in int32.
		const int64 Result = VoxelLayerExtent::ComputeVoxelCount(FIntVector(2048, 2048, 2048));
		TestTrue(TEXT("three large axes multiply out to a value beyond int32 range"), Result == 8589934592LL);
	}

	{
		// Degenerate dimensions: a zero axis yields zero voxels, and the minimal (1,1,1) grid yields
		// exactly one voxel.
		TestTrue(TEXT("a zero-sized axis yields zero voxels"), VoxelLayerExtent::ComputeVoxelCount(FIntVector(0, 10, 10)) == 0);
		TestTrue(TEXT("the minimal grid yields exactly one voxel"), VoxelLayerExtent::ComputeVoxelCount(FIntVector(1, 1, 1)) == 1);
	}

	{
		// An exact byte count match reports the layer as fully present.
		const bool Result = VoxelLayerExtent::HasFullVoxelData(96, FIntVector(2, 3, 4), 4);
		TestTrue(TEXT("a byte count that exactly matches VoxelCount * BytesPerVoxel is full"), Result);
	}

	{
		// One byte short of the exact match must be rejected, not merely warned about.
		const bool Result = VoxelLayerExtent::HasFullVoxelData(95, FIntVector(2, 3, 4), 4);
		TestFalse(TEXT("a byte count one short of the exact match is not full"), Result);
	}

	{
		// One byte over the exact match must also be rejected: the check requires "==", not ">=", so
		// a coincidentally larger buffer belonging to a different layer must not pass through.
		const bool Result = VoxelLayerExtent::HasFullVoxelData(97, FIntVector(2, 3, 4), 4);
		TestFalse(TEXT("a byte count one over the exact match is not full, because == is required, not >="), Result);
	}

	{
		// An empty buffer is never treated as full.
		const bool Result = VoxelLayerExtent::HasFullVoxelData(0, FIntVector(2, 3, 4), 4);
		TestFalse(TEXT("an empty buffer is never full"), Result);
	}

	{
		// The BytesPerVoxel = 1 path (e.g. a single skybridging byte layer) is exercised on its own.
		const bool FullResult = VoxelLayerExtent::HasFullVoxelData(24, FIntVector(2, 3, 4), 1);
		TestTrue(TEXT("a 1-byte-per-voxel layer with the exact byte count is full"), FullResult);

		const bool ShortResult = VoxelLayerExtent::HasFullVoxelData(23, FIntVector(2, 3, 4), 1);
		TestFalse(TEXT("a 1-byte-per-voxel layer one byte short is not full"), ShortResult);
	}

	{
		// A dimension containing zero always yields a non-positive voxel count, so the layer can
		// never be considered full regardless of the reported byte count.
		const bool ZeroLayerData = VoxelLayerExtent::HasFullVoxelData(0, FIntVector(0, 3, 4), 4);
		const bool NonZeroLayerData = VoxelLayerExtent::HasFullVoxelData(96, FIntVector(0, 3, 4), 4);
		TestFalse(TEXT("a zero-sized axis with a zero byte count is not full, since voxel count must be positive"), ZeroLayerData);
		TestFalse(TEXT("a zero-sized axis with a nonzero byte count is still not full"), NonZeroLayerData);
	}

	{
		// A negative dimension also yields a non-positive voxel count, so it must never be full.
		const bool Result = VoxelLayerExtent::HasFullVoxelData(96, FIntVector(-2, 3, 4), 4);
		TestFalse(TEXT("a negative axis is not full for any byte count"), Result);
	}

	{
		// Dimensions large enough to overflow int32 require far more than MAX_int32 bytes to be full.
		// No int32 LayerDataNum, including MAX_int32 itself, can satisfy the required byte count, so
		// the check must return false rather than crash or, if it were computed in 32bit, wrap around
		// and wrongly report success.
		const bool ZeroLayerData = VoxelLayerExtent::HasFullVoxelData(0, FIntVector(46341, 46341, 1), 4);
		const bool MaxLayerData = VoxelLayerExtent::HasFullVoxelData(MAX_int32, FIntVector(46341, 46341, 1), 4);
		TestFalse(TEXT("an overflowing dimension with zero bytes is not full"), ZeroLayerData);
		TestFalse(TEXT("an overflowing dimension with MAX_int32 bytes is still not full, since 64bit math must not wrap into a false match"), MaxLayerData);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
