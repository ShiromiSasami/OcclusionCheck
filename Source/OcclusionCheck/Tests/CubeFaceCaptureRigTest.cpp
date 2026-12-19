// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "CubeDepth/CubeFaceCaptureRig.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** 面番号ごとの期待する前方向(0=+X,1=-X,2=+Y,3=-Y,4=+Z,5=-Z)。 */
	const FVector ExpectedForward[NumCubeFaces] = {
		FVector(1.0, 0.0, 0.0), FVector(-1.0, 0.0, 0.0),
		FVector(0.0, 1.0, 0.0), FVector(0.0, -1.0, 0.0),
		FVector(0.0, 0.0, 1.0), FVector(0.0, 0.0, -1.0)
	};
}

/** 6面の前方向・上方向・回転の正しさとレンダーターゲット生成の防御を確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCubeFaceCaptureRigTest, "OcclusionCheck.CubeFaceCaptureRig",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCubeFaceCaptureRigTest::RunTest(const FString& Parameters)
{
	constexpr double Tolerance = 1.0e-3;

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		const FVector& Forward = FCubeFaceCaptureRig::GetFaceForward(FaceIndex);
		const FVector& Up = FCubeFaceCaptureRig::GetFaceUp(FaceIndex);

		TestTrue(*FString::Printf(TEXT("face %d looks along its own axis"), FaceIndex),
			Forward.Equals(ExpectedForward[FaceIndex], Tolerance));

		TestTrue(*FString::Printf(TEXT("face %d forward is unit length"), FaceIndex), FMath::Abs(Forward.Size() - 1.0) < Tolerance);
		TestTrue(*FString::Printf(TEXT("face %d up is unit length"), FaceIndex), FMath::Abs(Up.Size() - 1.0) < Tolerance);

		TestTrue(*FString::Printf(TEXT("face %d up is perpendicular to its forward"), FaceIndex),
			FMath::Abs(FVector::DotProduct(Forward, Up)) < Tolerance);

		const FRotator FaceRotation = FCubeFaceCaptureRig::GetFaceRotation(FaceIndex);

		TestTrue(*FString::Printf(TEXT("face %d rotation carries local +X onto the face forward"), FaceIndex),
			FaceRotation.RotateVector(FVector::ForwardVector).Equals(Forward, Tolerance));

		TestTrue(*FString::Printf(TEXT("face %d rotation carries local +Z onto the face up"), FaceIndex),
			FaceRotation.RotateVector(FVector::UpVector).Equals(Up, Tolerance));

		const FVector Side = FaceRotation.RotateVector(FVector::RightVector);
		TestTrue(*FString::Printf(TEXT("face %d rotation stays orthonormal"), FaceIndex),
			FMath::Abs(Side.Size() - 1.0) < Tolerance
			&& FMath::Abs(FVector::DotProduct(Side, Forward)) < Tolerance
			&& FMath::Abs(FVector::DotProduct(Side, Up)) < Tolerance);
	}

	{
		for (int32 AxisIndex = 0; AxisIndex < NumCubeFaces; ++AxisIndex)
		{
			int32 FacesOnAxis = 0;
			for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
			{
				if (FCubeFaceCaptureRig::GetFaceForward(FaceIndex).Equals(ExpectedForward[AxisIndex], Tolerance))
				{
					++FacesOnAxis;
				}
			}
			TestEqual(*FString::Printf(TEXT("exactly one face looks along signed axis %d"), AxisIndex), FacesOnAxis, 1);
		}
	}

	{
		TestNull(TEXT("no outer produces no render target"), FCubeFaceCaptureRig::CreateDepthRenderTarget(nullptr, 16));
		TestNull(TEXT("a zero resolution produces no render target"), FCubeFaceCaptureRig::CreateDepthRenderTarget(GetTransientPackage(), 0));
		TestNull(TEXT("a negative resolution produces no render target"), FCubeFaceCaptureRig::CreateDepthRenderTarget(GetTransientPackage(), -16));

		TStrongObjectPtr<UTextureRenderTarget2D> RenderTarget(FCubeFaceCaptureRig::CreateDepthRenderTarget(GetTransientPackage(), 16));
		if (TestNotNull(TEXT("a valid request produces a render target"), RenderTarget.Get()))
		{
			TestEqual(TEXT("the render target is the requested width"), RenderTarget->SizeX, 16);
			TestEqual(TEXT("the render target is square"), RenderTarget->SizeY, RenderTarget->SizeX);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
