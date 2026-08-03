// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Engine/EngineTypes.h"
#include "CameraOcclusionComponent.generated.h"

class USceneCaptureComponentCube;
class UTextureRenderTargetCube;
class UTexture2D;
class UCanvas;
class APlayerController;
struct FCubeOcclusionSample;

DECLARE_LOG_CATEGORY_EXTERN(LogCameraOcclusion, Log, All);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEnclosureStateChanged, bool, bIsEnclosed);

/**
 * Periodically captures a low-res scene-depth cubemap around the owning actor and reduces it to a
 * smoothed occlusion ratio, used to detect whether the actor is in an enclosed space or in the open.
 */
UCLASS(ClassGroup=(Audio), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API UCameraOcclusionComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UCameraOcclusionComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	int32 CubemapResolution = 16;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	float SkyDistance = 20000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	float SampleInterval = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	float SmoothingSpeed = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	float EnclosedThreshold = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	float OpenThreshold = 0.3f;

	/** Skip re-capturing if the owner hasn't moved far enough since the last capture, to save cost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	float MinCaptureMoveDistance = 50.0f;

	/** Draws the live occlusion ratio/state on screen each sample. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Debug")
	bool bShowDebug = false;

	/** On-screen size in pixels of the cross-layout cube-face mask panel drawn when bShowDebug is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Debug")
	FVector2D DebugMaskDisplaySize = FVector2D(576.0f, 432.0f);

	UPROPERTY(BlueprintReadOnly, Category="Occlusion")
	float OcclusionRatio = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category="Occlusion")
	bool bIsEnclosed = false;

	UPROPERTY(BlueprintAssignable, Category="Occlusion")
	FOnEnclosureStateChanged OnEnclosureStateChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Cheap periodic step: interpolates OcclusionRatio toward RawOcclusion and evaluates hysteresis. */
	void UpdateSmoothing();

	/** Event-driven: fires whenever DepthCapture's world transform actually changes (i.e. the owner moved). */
	void OnCaptureTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport);

	/** Shared by BeginPlay's initial capture and the movement event handler. */
	void CaptureAndReadback(const FVector& CurrentLocation);

	/** UDebugDrawService callback: draws the bShowDebug cubemap mask panel in the top-left corner. */
	void OnDebugDraw(UCanvas* Canvas, APlayerController* PC);

	/** Pushes a freshly-read FCubeOcclusionSample's mask pixels into DebugMaskTexture, creating it on first use. */
	void UpdateDebugMaskTexture(const FCubeOcclusionSample& Sample);

	/** Draws a debug sphere + coordinate axes at DepthCapture's world transform, gated by bShowDebug. */
	void DrawDebugCapturePoint();

	UPROPERTY()
	TObjectPtr<USceneCaptureComponentCube> DepthCapture;

	UPROPERTY()
	TObjectPtr<UTextureRenderTargetCube> DepthRenderTarget;

	UPROPERTY()
	TObjectPtr<UTexture2D> DebugMaskTexture;

	FDelegateHandle DebugDrawHandle;

	FTimerHandle SampleTimerHandle;

	FVector LastCaptureLocation = FVector::ZeroVector;

	/** Last measured raw occlusion (1 - open-sky fraction) from the most recent capture. */
	float RawOcclusion = 0.0f;
};
