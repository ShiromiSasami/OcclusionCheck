// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeFaceCaptureRig.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// The ECubeFace convention every part of the capture path is written against (and the order
	// SceneCaptureRendering.cpp's CalcCubeFaceTransform uses): 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z.
	const FVector ExpectedForward[NumCubeFaces] = {
		FVector(1.0, 0.0, 0.0), FVector(-1.0, 0.0, 0.0),
		FVector(0.0, 1.0, 0.0), FVector(0.0, -1.0, 0.0),
		FVector(0.0, 0.0, 1.0), FVector(0.0, 0.0, -1.0)
	};
}

/**
 * Covers the fixed face orientations in FCubeFaceCaptureRig. Everything downstream is written against
 * this convention -- the readbacks assume face N looks along axis N, and FCubeDepthFaceReduction's
 * flip/rotate tables were tuned to match it -- but nothing enforces it. A sign or index slip here does
 * not fail: the captures still render, the occlusion ratio still looks plausible, and every reading is
 * quietly taken from the wrong direction. Rotations are pure math over constant tables, so this needs
 * no world, actor or renderer.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCubeFaceCaptureRigTest, "OcclusionCheck.CubeFaceCaptureRig",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FCubeFaceCaptureRigTest::RunTest(const FString& Parameters)
{
	// Looser than KINDA_SMALL_NUMBER because the rotations round-trip through FRotator's float degrees;
	// this is about catching a wrong axis, not about the last bits of precision.
	constexpr double Tolerance = 1.0e-3;

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		const FVector& Forward = FCubeFaceCaptureRig::GetFaceForward(FaceIndex);
		const FVector& Up = FCubeFaceCaptureRig::GetFaceUp(FaceIndex);

		TestTrue(*FString::Printf(TEXT("face %d looks along its own axis"), FaceIndex),
			Forward.Equals(ExpectedForward[FaceIndex], Tolerance));

		TestTrue(*FString::Printf(TEXT("face %d forward is unit length"), FaceIndex), FMath::Abs(Forward.Size() - 1.0) < Tolerance);
		TestTrue(*FString::Printf(TEXT("face %d up is unit length"), FaceIndex), FMath::Abs(Up.Size() - 1.0) < Tolerance);

		// MakeFromXZ orthogonalizes Z against X silently, so a table whose up leans into its own forward
		// would still build a valid-looking rotation -- with an up nobody chose. Pin the tables instead.
		TestTrue(*FString::Printf(TEXT("face %d up is perpendicular to its forward"), FaceIndex),
			FMath::Abs(FVector::DotProduct(Forward, Up)) < Tolerance);

		// The rotation is what actually reaches the capture component, so check it reproduces both axes
		// rather than trusting that MakeFromXZ consumed the tables the way we expect.
		const FRotator FaceRotation = FCubeFaceCaptureRig::GetFaceRotation(FaceIndex);

		TestTrue(*FString::Printf(TEXT("face %d rotation carries local +X onto the face forward"), FaceIndex),
			FaceRotation.RotateVector(FVector::ForwardVector).Equals(Forward, Tolerance));

		TestTrue(*FString::Printf(TEXT("face %d rotation carries local +Z onto the face up"), FaceIndex),
			FaceRotation.RotateVector(FVector::UpVector).Equals(Up, Tolerance));

		// A rotation must not scale or skew: the third axis has to come out unit length and perpendicular
		// to the other two, which it would not if the tables produced a degenerate basis.
		const FVector Side = FaceRotation.RotateVector(FVector::RightVector);
		TestTrue(*FString::Printf(TEXT("face %d rotation stays orthonormal"), FaceIndex),
			FMath::Abs(Side.Size() - 1.0) < Tolerance
			&& FMath::Abs(FVector::DotProduct(Side, Forward)) < Tolerance
			&& FMath::Abs(FVector::DotProduct(Side, Up)) < Tolerance);
	}

	{
		// Every signed axis is covered exactly once. Two faces pointing the same way would leave a
		// direction of the cube unsampled while double-counting another, which the open-sky fraction has
		// no way to notice: it would just be wrong.
		//
		// Counted per axis rather than as one total. A total only says the matches add up to six, which
		// the duplicate case above satisfies just as well as the correct one does -- the doubled axis
		// contributes the match the missing axis did not. Requiring each axis to be claimed by exactly
		// one face is the check the comment above actually describes, and it is the same shape as
		// CubeDepthFaceReductionTest's pairwise "faces claim different cells".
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
		// The render target factory answers with nothing rather than building a degenerate target. This is
		// safe to rely on because both readback paths skip a face whose target is null -- but that is a
		// property of other classes, so pin the contract here where it is produced.
		TestNull(TEXT("no outer produces no render target"), FCubeFaceCaptureRig::CreateDepthRenderTarget(nullptr, 16));
		TestNull(TEXT("a zero resolution produces no render target"), FCubeFaceCaptureRig::CreateDepthRenderTarget(GetTransientPackage(), 0));
		TestNull(TEXT("a negative resolution produces no render target"), FCubeFaceCaptureRig::CreateDepthRenderTarget(GetTransientPackage(), -16));

		// The valid case still builds a square target at the requested size, so the guard rejects only what
		// it is meant to: FCubeDepthSyncReadback derives the face size from the readback and would skip a
		// non-square one.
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
