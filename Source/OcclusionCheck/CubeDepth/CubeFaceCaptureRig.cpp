// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeFaceCaptureRig.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SceneComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Math/RotationMatrix.h"

namespace
{
	// Forward/up per ECubeFace index (0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z), matching
	// SceneCaptureRendering.cpp's CalcCubeFaceTransform so the 6 fixed-rotation 2D captures line up
	// exactly with the FaceIndex convention used by FCubeDepthFaceReduction.
	const FVector GFaceForward[NumCubeFaces] = {
		FVector(1.0f, 0.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f),
		FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, -1.0f, 0.0f),
		FVector(0.0f, 0.0f, 1.0f), FVector(0.0f, 0.0f, -1.0f)
	};
	const FVector GFaceUp[NumCubeFaces] = {
		FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f),
		FVector(0.0f, 0.0f, -1.0f), FVector(0.0f, 0.0f, 1.0f),
		FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f)
	};
}

const FVector& FCubeFaceCaptureRig::GetFaceForward(int32 FaceIndex)
{
	return GFaceForward[FaceIndex];
}

const FVector& FCubeFaceCaptureRig::GetFaceUp(int32 FaceIndex)
{
	return GFaceUp[FaceIndex];
}

FRotator FCubeFaceCaptureRig::GetFaceRotation(int32 FaceIndex)
{
	return FRotationMatrix::MakeFromXZ(GFaceForward[FaceIndex], GFaceUp[FaceIndex]).Rotator();
}

void FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(USceneCaptureComponent2D* Capture, float SkyDistance)
{
	// Checked here rather than trusting the caller, the way FCubeDepthSyncReadback::SampleFace() checks its
	// render target: these are public API, and a rig that failed to create one of its six faces should lose
	// that face's configuration, not the whole call.
	if (Capture == nullptr)
	{
		return;
	}

	Capture->CaptureSource = SCS_SceneDepth;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->MaxViewDistanceOverride = SkyDistance;
	Capture->FOVAngle = 90.0f;
}

void FCubeFaceCaptureRig::AttachAndOrientFaceCapture(USceneCaptureComponent2D* Capture, USceneComponent* AttachParent, int32 FaceIndex)
{
	if (Capture == nullptr || AttachParent == nullptr)
	{
		return;
	}

	Capture->AttachToComponent(AttachParent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	Capture->SetUsingAbsoluteRotation(true);
	Capture->SetWorldRotation(GetFaceRotation(FaceIndex));
}

UTextureRenderTarget2D* FCubeFaceCaptureRig::CreateDepthRenderTarget(UObject* Outer, int32 Resolution)
{
	// A zero or negative resolution would ask InitCustomFormat for a 0x0 target. Returning nothing is a
	// usable answer here because the readback paths both skip a face whose target is null, leaving it at
	// the aggregator's "unsampled = open" default -- the same degradation they take for a failed capture.
	if (Outer == nullptr || Resolution <= 0)
	{
		return nullptr;
	}

	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(Outer);
	RenderTarget->InitCustomFormat(Resolution, Resolution, PF_R32_FLOAT, false);
	return RenderTarget;
}

void FCubeFaceCaptureRig::ApplyBlacklistToCapture(USceneCaptureComponent2D* Capture, const TArray<TObjectPtr<AActor>>& BlacklistActors,
	bool bHideParticles, bool bHideFoliage, bool bHideSkeletalMeshes, bool bHideTranslucency, bool bHideDecals)
{
	if (Capture == nullptr)
	{
		return;
	}

	Capture->HiddenActors = BlacklistActors;
	Capture->ShowFlags.SetParticles(!bHideParticles);
	Capture->ShowFlags.SetInstancedFoliage(!bHideFoliage);
	Capture->ShowFlags.SetSkeletalMeshes(!bHideSkeletalMeshes);
	Capture->ShowFlags.SetTranslucency(!bHideTranslucency);
	Capture->ShowFlags.SetDecals(!bHideDecals);
}

void FCubeFaceCaptureRig::ApplyBlacklistToAllFaces(TObjectPtr<USceneCaptureComponent2D> (&FaceCaptures)[NumCubeFaces], const TArray<TObjectPtr<AActor>>& BlacklistActors,
	bool bHideParticles, bool bHideFoliage, bool bHideSkeletalMeshes, bool bHideTranslucency, bool bHideDecals)
{
	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		ApplyBlacklistToCapture(FaceCaptures[FaceIndex], BlacklistActors, bHideParticles, bHideFoliage, bHideSkeletalMeshes, bHideTranslucency, bHideDecals);
	}
}
