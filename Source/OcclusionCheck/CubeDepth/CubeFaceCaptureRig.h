// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "CubeDepth/CubeOcclusionSample.h"

class USceneCaptureComponent2D;
class USceneComponent;
class UTextureRenderTarget2D;
class UObject;
class AActor;

/**
 * Shared setup/configuration logic for a rig of 6 world-axis-fixed USceneCaptureComponent2D's used as a
 * cube-face depth capture (0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z), matching SceneCaptureRendering.cpp's
 * CalcCubeFaceTransform so the fixed rotations line up with the FaceIndex convention used by
 * FCubeDepthFaceReduction. Used by both URuntimeOcclusionCheckComponent and AOcclusionBakeVolume
 * so the two don't duplicate cube-rig setup.
 */
struct OCCLUSIONCHECK_API FCubeFaceCaptureRig
{
	static const FVector& GetFaceForward(int32 FaceIndex);
	static const FVector& GetFaceUp(int32 FaceIndex);
	static FRotator GetFaceRotation(int32 FaceIndex);

	/** Sets CaptureSource/bCaptureEveryFrame/bCaptureOnMovement/MaxViewDistanceOverride/FOVAngle on a freshly created face capture. */
	static void ConfigureFaceCaptureDefaults(USceneCaptureComponent2D* Capture, float SkyDistance);

	/** Attaches Capture to AttachParent (snap, no scale) and sets its fixed absolute world rotation for FaceIndex. */
	static void AttachAndOrientFaceCapture(USceneCaptureComponent2D* Capture, USceneComponent* AttachParent, int32 FaceIndex);

	/** Creates and initializes a PF_R32_FLOAT depth render target of Resolution x Resolution, outered to Outer. */
	static UTextureRenderTarget2D* CreateDepthRenderTarget(UObject* Outer, int32 Resolution);

	/** Applies BlacklistActors and the bHideX show-flag toggles to a single face capture. */
	static void ApplyBlacklistToCapture(USceneCaptureComponent2D* Capture, const TArray<TObjectPtr<AActor>>& BlacklistActors,
		bool bHideParticles, bool bHideFoliage, bool bHideSkeletalMeshes, bool bHideTranslucency, bool bHideDecals);

	/** Applies BlacklistActors and the bHideX show-flag toggles to all 6 faces of a rig. */
	static void ApplyBlacklistToAllFaces(TObjectPtr<USceneCaptureComponent2D> (&FaceCaptures)[NumCubeFaces], const TArray<TObjectPtr<AActor>>& BlacklistActors,
		bool bHideParticles, bool bHideFoliage, bool bHideSkeletalMeshes, bool bHideTranslucency, bool bHideDecals);
};
