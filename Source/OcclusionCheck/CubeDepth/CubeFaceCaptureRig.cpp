// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "CubeDepth/CubeFaceCaptureRig.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SceneComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Math/RotationMatrix.h"

namespace
{
	// 各面(0=+X,1=-X,2=+Y,3=-Y,4=+Z,5=-Z)固定回転の前方・上方向ベクトル。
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
