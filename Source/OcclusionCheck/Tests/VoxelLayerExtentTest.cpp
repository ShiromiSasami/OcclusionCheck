// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Probe/VoxelLayerExtent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/** ボクセル数の64bit計算とレイヤーデータ完全性判定の境界条件を確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoxelLayerExtentTest, "OcclusionCheck.VoxelLayerExtent",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FVoxelLayerExtentTest::RunTest(const FString& Parameters)
{
	{
		const int64 Result = VoxelLayerExtent::ComputeVoxelCount(FIntVector(2, 3, 4));
		TestTrue(TEXT("a small voxel count is the plain product"), Result == 24);
	}

	{
		const int64 Result = VoxelLayerExtent::ComputeVoxelCount(FIntVector(46341, 46341, 1));
		TestTrue(TEXT("a voxel count past int32 is computed in 64bit instead of wrapping"), Result == 2147488281LL);
		TestTrue(TEXT("the 64bit voxel count is positive, not a wrapped negative value"), Result > 0);
	}

	{
		const int64 Result = VoxelLayerExtent::ComputeVoxelCount(FIntVector(2048, 2048, 2048));
		TestTrue(TEXT("three large axes multiply out to a value beyond int32 range"), Result == 8589934592LL);
	}

	{
		TestTrue(TEXT("a zero-sized axis yields zero voxels"), VoxelLayerExtent::ComputeVoxelCount(FIntVector(0, 10, 10)) == 0);
		TestTrue(TEXT("the minimal grid yields exactly one voxel"), VoxelLayerExtent::ComputeVoxelCount(FIntVector(1, 1, 1)) == 1);
	}

	{
		const bool Result = VoxelLayerExtent::HasFullVoxelData(96, FIntVector(2, 3, 4), 4);
		TestTrue(TEXT("a byte count that exactly matches VoxelCount * BytesPerVoxel is full"), Result);
	}

	{
		const bool Result = VoxelLayerExtent::HasFullVoxelData(95, FIntVector(2, 3, 4), 4);
		TestFalse(TEXT("a byte count one short of the exact match is not full"), Result);
	}

	{
		const bool Result = VoxelLayerExtent::HasFullVoxelData(97, FIntVector(2, 3, 4), 4);
		TestFalse(TEXT("a byte count one over the exact match is not full, because == is required, not >="), Result);
	}

	{
		const bool Result = VoxelLayerExtent::HasFullVoxelData(0, FIntVector(2, 3, 4), 4);
		TestFalse(TEXT("an empty buffer is never full"), Result);
	}

	{
		const bool FullResult = VoxelLayerExtent::HasFullVoxelData(24, FIntVector(2, 3, 4), 1);
		TestTrue(TEXT("a 1-byte-per-voxel layer with the exact byte count is full"), FullResult);

		const bool ShortResult = VoxelLayerExtent::HasFullVoxelData(23, FIntVector(2, 3, 4), 1);
		TestFalse(TEXT("a 1-byte-per-voxel layer one byte short is not full"), ShortResult);
	}

	{
		const bool ZeroLayerData = VoxelLayerExtent::HasFullVoxelData(0, FIntVector(0, 3, 4), 4);
		const bool NonZeroLayerData = VoxelLayerExtent::HasFullVoxelData(96, FIntVector(0, 3, 4), 4);
		TestFalse(TEXT("a zero-sized axis with a zero byte count is not full, since voxel count must be positive"), ZeroLayerData);
		TestFalse(TEXT("a zero-sized axis with a nonzero byte count is still not full"), NonZeroLayerData);
	}

	{
		const bool Result = VoxelLayerExtent::HasFullVoxelData(96, FIntVector(-2, 3, 4), 4);
		TestFalse(TEXT("a negative axis is not full for any byte count"), Result);
	}

	{
		const bool ZeroLayerData = VoxelLayerExtent::HasFullVoxelData(0, FIntVector(46341, 46341, 1), 4);
		const bool MaxLayerData = VoxelLayerExtent::HasFullVoxelData(MAX_int32, FIntVector(46341, 46341, 1), 4);
		TestFalse(TEXT("an overflowing dimension with zero bytes is not full"), ZeroLayerData);
		TestFalse(TEXT("an overflowing dimension with MAX_int32 bytes is still not full, since 64bit math must not wrap into a false match"), MaxLayerData);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
