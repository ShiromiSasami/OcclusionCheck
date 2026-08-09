// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Engine/EngineTypes.h"
#include "CubeDepthAsyncReadback.h"
#include "CubeFaceAggregator.h"
#include "RuntimeOcclusionCheckComponent.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UTexture2D;
class UCanvas;
class APlayerController;
struct FCubeOcclusionSample;

DECLARE_LOG_CATEGORY_EXTERN(LogRuntimeOcclusion, Log, All);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEnclosureStateChanged, bool, bIsEnclosed);

/**
 * Periodically captures a low-res scene-depth cubemap around the owning actor and reduces it to a
 * smoothed occlusion ratio, used to detect whether the actor is in an enclosed space or in the open.
 *
 * Unifies what used to be two separate components (USyncRuntimeOcclusionComponent and
 * UAsyncRuntimeOcclusionComponent) behind two independent toggles:
 *  - bUseAsyncReadback: blocking (stalls the game thread until the GPU copy completes) vs. non-blocking
 *    (FCubeDepthAsyncReadback, spread across however many frames the copy actually takes) readback.
 *  - bCaptureAllFacesPerTrigger: capture and aggregate all 6 faces on every movement trigger (one fresh
 *    sample per trigger, more render cost) vs. round-robin one face per trigger (cheaper per trigger,
 *    but the 6 faces making up one aggregate sample may have been captured from slightly different
 *    owner positions, up to ~6x MinCaptureMoveDistance apart -- acceptable given OcclusionRatio is
 *    already smoothed via SmoothingSpeed).
 * All 4 combinations are meaningful, so both are exposed as orthogonal properties rather than a
 * single mode enum.
 *
 * The 6 cube faces are always captured with 6 independent, world-axis-fixed USceneCaptureComponent2D's
 * rather than a single USceneCaptureComponentCube: CaptureScene() on a cube component always renders
 * all 6 faces internally in one burst, which would make bCaptureAllFacesPerTrigger=false impossible to
 * honor cheaply. Using 6 separate 2D captures lets a single trigger capture just one face when desired.
 */
UCLASS(ClassGroup=(Audio), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API URuntimeOcclusionCheckComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	URuntimeOcclusionCheckComponent();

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
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="1.0", UIMin="1.0", UIMax="100.0"))
	float MinCaptureMoveDistance = 10.0f;

	/** True: non-blocking GPU->CPU readback spread across frames. False: blocking readback that stalls the game thread on every capture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Performance")
	bool bUseAsyncReadback = true;

	/** True: capture and aggregate all 6 faces on every movement trigger. False: round-robin one face per trigger. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Performance")
	bool bCaptureAllFacesPerTrigger = false;

	/** Actors excluded from every face's depth capture (applied as HiddenActors on all 6 FaceCaptures). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	TArray<AActor*> BlacklistActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideParticles = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideFoliage = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideSkeletalMeshes = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideTranslucency = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideDecals = false;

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
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	/** Cheap periodic step: interpolates OcclusionRatio toward RawOcclusion and evaluates hysteresis. */
	void UpdateSmoothing();

	/** Event-driven: fires whenever this component's own world transform changes (i.e. the owner moved). */
	void OnCaptureTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport);

	/**
	 * Captures 1 face (round robin) or all 6 (bCaptureAllFacesPerTrigger) starting from CurrentLocation,
	 * enqueues the captured face indices into PendingFaceQueue, and then either starts the next async
	 * readback or, in blocking mode, drains the whole queue synchronously before returning.
	 */
	void TriggerCapture(const FVector& CurrentLocation);

	/** Pops the front of PendingFaceQueue and starts its async readback. No-op if a readback is already in flight or the queue is empty. */
	void StartNextAsyncReadback();

	/** Applies a freshly completed aggregate sample (RawOcclusion/debug mask) and, while still priming, drives the next round-robin capture. */
	void ConsumeSample(const FCubeOcclusionSample& Sample);

	/** UDebugDrawService callback: draws the bShowDebug cubemap mask panel in the top-left corner. */
	void OnDebugDraw(UCanvas* Canvas, APlayerController* PC);

	/** Pushes a freshly-read FCubeOcclusionSample's mask pixels into DebugMaskTexture, creating it on first use. */
	void UpdateDebugMaskTexture(const FCubeOcclusionSample& Sample);

	/** Draws a debug sphere at this component's location plus one coordinate axes triad per fixed face direction, gated by bShowDebug. */
	void DrawDebugCapturePoint();

	/** Applies BlacklistActors and the bHideX show-flag toggles to all 6 FaceCaptures. Called once from BeginPlay. */
	void ApplyCaptureBlacklist();

	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> FaceCaptures[6];

	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> FaceRenderTargets[6];

	UPROPERTY()
	TObjectPtr<UTexture2D> DebugMaskTexture;

	FDelegateHandle DebugDrawHandle;

	FTimerHandle SampleTimerHandle;

	FVector LastCaptureLocation = FVector::ZeroVector;

	/** Last measured raw occlusion (1 - open-sky fraction) from the most recently completed readback. */
	float RawOcclusion = 0.0f;

	/** Non-blocking RHI readback state machine for the current/most recent single-face capture. Only driven when bUseAsyncReadback is true. */
	FCubeDepthAsyncReadback AsyncReadback;

	/** Shared 6-face aggregation state, fed by both the synchronous (FCubeDepthSyncReadback) and asynchronous (AsyncReadback) readback paths. */
	FCubeFaceAggregator Aggregator;

	/** Face indices captured but not yet read back. Async mode drains this one face at a time across ticks; sync mode drains it fully inside TriggerCapture. */
	TArray<int32> PendingFaceQueue;

	/** Index into FaceCaptures/FaceRenderTargets of the next face to capture in round-robin mode (0..5). */
	int32 NextFaceToCapture = 0;

	/** Counts completed faces during the BeginPlay priming pass, before movement-gated capture takes over. */
	int32 PrimeFacesCompleted = 0;

	/** True once all 6 faces have been captured at least once (BeginPlay priming pass complete). */
	bool bInitialPrimeComplete = false;
};
