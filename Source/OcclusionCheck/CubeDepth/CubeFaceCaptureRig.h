// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "CubeDepth/CubeOcclusionSample.h"

class USceneCaptureComponent2D;
class USceneComponent;
class UTextureRenderTarget2D;
class UObject;
class AActor;

/** 6面固定回転のSceneCaptureComponent2Dキューブリグに共通の設定処理。 */
struct OCCLUSIONCHECK_API FCubeFaceCaptureRig
{
	static const FVector& GetFaceForward(int32 FaceIndex);
	static const FVector& GetFaceUp(int32 FaceIndex);
	static FRotator GetFaceRotation(int32 FaceIndex);

	/** 新規作成した面キャプチャにCaptureSource等の既定値を設定する。 */
	static void ConfigureFaceCaptureDefaults(USceneCaptureComponent2D* Capture, float SkyDistance);

	/** CaptureをAttachParentへ付与し、FaceIndexに応じた固定ワールド回転を設定する。 */
	static void AttachAndOrientFaceCapture(USceneCaptureComponent2D* Capture, USceneComponent* AttachParent, int32 FaceIndex);

	/** Outerを所有者にResolution四方のPF_R32_FLOATデプスRTを作成する。 */
	static UTextureRenderTarget2D* CreateDepthRenderTarget(UObject* Outer, int32 Resolution);

	/** BlacklistActorsと非表示フラグ群を1つの面キャプチャへ適用する。 */
	static void ApplyBlacklistToCapture(USceneCaptureComponent2D* Capture, const TArray<TObjectPtr<AActor>>& BlacklistActors,
		bool bHideParticles, bool bHideFoliage, bool bHideSkeletalMeshes, bool bHideTranslucency, bool bHideDecals);

	/** BlacklistActorsと非表示フラグ群をリグの6面全てへ適用する。 */
	static void ApplyBlacklistToAllFaces(TObjectPtr<USceneCaptureComponent2D> (&FaceCaptures)[NumCubeFaces], const TArray<TObjectPtr<AActor>>& BlacklistActors,
		bool bHideParticles, bool bHideFoliage, bool bHideSkeletalMeshes, bool bHideTranslucency, bool bHideDecals);
};
