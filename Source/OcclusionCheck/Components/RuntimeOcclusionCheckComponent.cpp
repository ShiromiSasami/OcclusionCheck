// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/RuntimeOcclusionCheckComponent.h"
#include "CubeDepth/CubeDepthSyncReadback.h"
#include "CubeDepth/CubeFaceCaptureRig.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/Canvas.h"
#include "Debug/DebugDrawService.h"
#include "DrawDebugHelpers.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "RenderingThread.h"

DEFINE_LOG_CATEGORY(LogRuntimeOcclusion);

URuntimeOcclusionCheckComponent::URuntimeOcclusionCheckComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	FaceCaptures[0] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_PosX"));
	FaceCaptures[1] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_NegX"));
	FaceCaptures[2] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_PosY"));
	FaceCaptures[3] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_NegY"));
	FaceCaptures[4] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_PosZ"));
	FaceCaptures[5] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_NegZ"));

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(FaceCaptures[FaceIndex], GetEffectiveSkyDistance());
	}
}

void URuntimeOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		FCubeFaceCaptureRig::AttachAndOrientFaceCapture(FaceCaptures[FaceIndex], this, FaceIndex);
	}

	TriggerCapture(GetComponentLocation());

	TransformUpdated.AddUObject(this, &URuntimeOcclusionCheckComponent::OnCaptureTransformUpdated);

	GetWorld()->GetTimerManager().SetTimer(SampleTimerHandle, this, &URuntimeOcclusionCheckComponent::UpdateSmoothing, SampleInterval, true);

	DebugDrawHandle = UDebugDrawService::Register(TEXT("Game"), FDebugDrawDelegate::CreateUObject(this, &URuntimeOcclusionCheckComponent::OnDebugDraw));
}

void URuntimeOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UDebugDrawService::Unregister(DebugDrawHandle);
	GetWorld()->GetTimerManager().ClearTimer(SampleTimerHandle);
	TransformUpdated.RemoveAll(this);

	if (AsyncReadback.IsRequestInFlight())
	{
		// A render command holding a raw pointer to AsyncReadback (and to this component's
		// FaceRenderTargets resource) may still be queued; flush before the component is destroyed.
		FlushRenderingCommands();
	}

	Super::EndPlay(EndPlayReason);
}

void URuntimeOcclusionCheckComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// A request already in flight keeps being driven even after bUseAsyncReadback is turned off at
	// runtime: its reduce command writes Aggregator from the render thread, and abandoning it here would
	// leave the blocking path in TriggerCapture() writing the same aggregator concurrently.
	if (!bUseAsyncReadback && !AsyncReadback.IsRequestInFlight())
	{
		return;
	}

	AsyncReadback.Poll();

	if (AsyncReadback.HasResult())
	{
		ConsumeSample(AsyncReadback.TakeResult());

		// Only chain another async readback while the component is still in async mode. After a runtime
		// switch to blocking, letting the chain continue would keep the component on the async path
		// indefinitely; stopping here lets the next TriggerCapture() drain the queue synchronously,
		// which is now safe because no reduce command is left touching Aggregator.
		if (bUseAsyncReadback)
		{
			StartNextAsyncReadback();
		}
	}
}

void URuntimeOcclusionCheckComponent::OnCaptureTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	if (!bInitialPrimeComplete)
	{
		// Priming drives its own capture sequence; ignore movement until it's done.
		return;
	}

	const FVector CurrentLocation = UpdatedComponent->GetComponentLocation();

	if (FVector::Dist(CurrentLocation, LastCaptureLocation) >= MinCaptureMoveDistance)
	{
		TriggerCapture(CurrentLocation);
	}
}

void URuntimeOcclusionCheckComponent::TriggerCapture(const FVector& CurrentLocation)
{
	// Refresh the debug gizmo only on real capture events (before this trigger's captures/readback run),
	// instead of every SampleInterval timer tick.
	DrawDebugCapturePoint();

	LastCaptureLocation = CurrentLocation;

	// Re-applied per trigger rather than once at BeginPlay: every blacklist property is BlueprintReadWrite
	// and editable in the details panel, so a change made after BeginPlay would otherwise never reach the
	// face captures. Six HiddenActors assignments and five show-flag writes are negligible next to the
	// scene captures this trigger is about to issue. AOcclusionBakeVolume::EnsureCaptureRig() re-applies
	// its own settings between bakes for the same reason.
	ApplyCaptureBlacklist();
	EnsureCaptureRig();

	if (bCaptureAllFacesPerTrigger)
	{
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			FaceCaptures[FaceIndex]->CaptureScene();
			PendingFaceQueue.AddUnique(FaceIndex);
		}
	}
	else
	{
		FaceCaptures[NextFaceToCapture]->CaptureScene();
		PendingFaceQueue.AddUnique(NextFaceToCapture);
		NextFaceToCapture = (NextFaceToCapture + 1) % NumCubeFaces;
	}

	// bUseAsyncReadback is BlueprintReadWrite and can be flipped mid-play, so the mode this trigger
	// actually runs in also depends on whether an async request is still outstanding: the blocking drain
	// below writes Aggregator from the game thread, which must not overlap an in-flight reduce command
	// writing it from the render thread. TickComponent() keeps polling until that request clears, and
	// this trigger stays on the async path until it does.
	if (bUseAsyncReadback || AsyncReadback.IsRequestInFlight())
	{
		StartNextAsyncReadback();
	}
	else
	{
		// Blocking mode never leaves work queued across frames; drain everything captured above now.
		while (PendingFaceQueue.Num() > 0)
		{
			const int32 FaceIndex = PendingFaceQueue[0];
			PendingFaceQueue.RemoveAt(0);
			// The mask is debug-only output, and building it costs a branch, a cell-coordinate computation
			// and an FColor store per texel in ReduceFace, plus two copies of the whole cross image per
			// readback. bShowDebug is off by default, so asking for it unconditionally would spend all of
			// that on every capture in normal use. The aggregator handles the flag changing at runtime:
			// it allocates the mask on the first submission that asks for one.
			FCubeDepthSyncReadback::SampleFace(FaceRenderTargets[FaceIndex], FaceIndex, GetEffectiveSkyDistance(), /*bBuildMask=*/bShowDebug, Aggregator);
			ConsumeSample(Aggregator.GetSample());
		}
	}
}

void URuntimeOcclusionCheckComponent::StartNextAsyncReadback()
{
	if (AsyncReadback.IsRequestInFlight() || PendingFaceQueue.Num() == 0)
	{
		return;
	}

	const int32 FaceIndex = PendingFaceQueue[0];
	PendingFaceQueue.RemoveAt(0);
	AsyncReadback.RequestFaceReadback(FaceIndex, FaceRenderTargets[FaceIndex], GetEffectiveSkyDistance(), /*bBuildMask=*/bShowDebug, Aggregator);
}

void URuntimeOcclusionCheckComponent::ConsumeSample(const FCubeOcclusionSample& Sample)
{
	RawOcclusion = 1.0f - Sample.OpenFraction;
	UpdateDebugMaskTexture(Sample);

	if (!bInitialPrimeComplete)
	{
		// Prime all 6 faces once up front (regardless of movement) so a stationary spawn inside an
		// enclosed space is reported correctly from the start, instead of waiting on however many
		// movement-triggered captures it takes to cycle through every face.
		++PrimeFacesCompleted;
		if (PrimeFacesCompleted >= NumCubeFaces)
		{
			bInitialPrimeComplete = true;
		}
		else if (!bCaptureAllFacesPerTrigger && PendingFaceQueue.Num() == 0 && !AsyncReadback.IsRequestInFlight())
		{
			// Round-robin priming only: a burst trigger already queued/is queuing all 6 faces on its
			// own, so only round-robin (one face per trigger) needs this to keep driving itself.
			TriggerCapture(GetComponentLocation());
		}
	}
}

void URuntimeOcclusionCheckComponent::UpdateDebugMaskTexture(const FCubeOcclusionSample& Sample)
{
	// Only OnDebugDraw consumes DebugMaskTexture, so there is nothing to keep current while debug
	// drawing is off. Checked here rather than relying on the mask being empty: turning bShowDebug off
	// leaves whatever the aggregator last built still allocated, and without this the component would
	// go on uploading that stale image to the GPU on every readback.
	if (!bShowDebug)
	{
		return;
	}

	// The dimensions and the pixel array are filled in by FCubeFaceAggregator and always move together,
	// but this is the one consumer that copies MaskWidth * MaskHeight bytes out of the array, so it
	// verifies the pair rather than trusting it: an empty array would make GetData() null and a short
	// one would read past its end.
	if (!Sample.HasConsistentMask())
	{
		return;
	}

	const int32 PixelCount = Sample.MaskWidth * Sample.MaskHeight;

	if (DebugMaskTexture == nullptr || DebugMaskTexture->GetSizeX() != Sample.MaskWidth || DebugMaskTexture->GetSizeY() != Sample.MaskHeight)
	{
		DebugMaskTexture = UTexture2D::CreateTransient(Sample.MaskWidth, Sample.MaskHeight, PF_B8G8R8A8);
		DebugMaskTexture->Filter = TF_Nearest;
		DebugMaskTexture->UpdateResource();
	}

	const int32 BufferSize = PixelCount * sizeof(FColor);
	uint8* CopiedPixels = static_cast<uint8*>(FMemory::Malloc(BufferSize));
	FMemory::Memcpy(CopiedPixels, Sample.MaskPixels.GetData(), BufferSize);

	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D[1];
	Region[0] = FUpdateTextureRegion2D(0, 0, 0, 0, Sample.MaskWidth, Sample.MaskHeight);

	DebugMaskTexture->UpdateTextureRegions(0, 1, Region, Sample.MaskWidth * sizeof(FColor), sizeof(FColor), CopiedPixels,
		[](uint8* InSrcData, const FUpdateTextureRegion2D* InRegions)
		{
			FMemory::Free(InSrcData);
			delete[] InRegions;
		});
}

void URuntimeOcclusionCheckComponent::OnDebugDraw(UCanvas* Canvas, APlayerController* PC)
{
	if (!bShowDebug || DebugMaskTexture == nullptr || Canvas == nullptr)
	{
		return;
	}

	const float OriginX = 20.0f;
	const float OriginY = 20.0f;

	Canvas->K2_DrawTexture(DebugMaskTexture, FVector2D(OriginX, OriginY), DebugMaskDisplaySize,
		FVector2D::ZeroVector, FVector2D::UnitVector, FLinearColor::White, BLEND_Opaque);

	const float CellWidth = DebugMaskDisplaySize.X / static_cast<float>(CubeCrossColumns);
	const float CellHeight = DebugMaskDisplaySize.Y / static_cast<float>(CubeCrossRows);
	for (int32 Col = 1; Col < CubeCrossColumns; ++Col)
	{
		const float X = OriginX + Col * CellWidth;
		Canvas->K2_DrawLine(FVector2D(X, OriginY), FVector2D(X, OriginY + DebugMaskDisplaySize.Y), 1.0f, FLinearColor::Black);
	}
	for (int32 Row = 1; Row < CubeCrossRows; ++Row)
	{
		const float Y = OriginY + Row * CellHeight;
		Canvas->K2_DrawLine(FVector2D(OriginX, Y), FVector2D(OriginX + DebugMaskDisplaySize.X, Y), 1.0f, FLinearColor::Black);
	}

	Canvas->SetDrawColor(FColor::White);
	Canvas->DrawText(GEngine->GetSmallFont(), TEXT("Occlusion Mask (green=open, red=occluded)"), OriginX, OriginY - 16.0f);
}

void URuntimeOcclusionCheckComponent::UpdateSmoothing()
{
	const bool bEnclosureChanged = FOcclusionSmoothing::UpdateRatioAndEnclosure(RawOcclusion, SampleInterval, SmoothingSpeed, EnclosedThreshold, OpenThreshold, OcclusionRatio, bIsEnclosed);

	// Both values are read after the update so the pair is a consistent snapshot: logging the
	// pre-update enclosure state next to the post-update ratio contradicted the "Enclosure state
	// changed" line on the very tick the state flipped.
	UE_LOG(LogRuntimeOcclusion, Verbose, TEXT("OcclusionRatio=%.2f bIsEnclosed=%d"), OcclusionRatio, bIsEnclosed);

	if (bEnclosureChanged)
	{
		UE_LOG(LogRuntimeOcclusion, Log, TEXT("Enclosure state changed: %s"), bIsEnclosed ? TEXT("Enclosed") : TEXT("Open"));
		OnEnclosureStateChanged.Broadcast(bIsEnclosed);
	}

	if (bShowDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(reinterpret_cast<uint64>(this), SampleInterval * 1.5f, FColor::Cyan,
			FString::Printf(TEXT("OcclusionRatio=%.2f  %s"), OcclusionRatio, bIsEnclosed ? TEXT("ENCLOSED") : TEXT("OPEN")));
	}
}

void URuntimeOcclusionCheckComponent::DrawDebugCapturePoint()
{
	if (!bShowDebug)
	{
		return;
	}

	const FVector Location = GetComponentLocation();
	const float Duration = SampleInterval * 1.5f;

	DrawDebugSphere(GetWorld(), Location, 15.0f, 12, FColor::Yellow, false, Duration, 0, 1.5f);

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		if (FaceCaptures[FaceIndex] != nullptr)
		{
			DrawDebugCoordinateSystem(GetWorld(), Location, FaceCaptures[FaceIndex]->GetComponentRotation(), 50.0f, false, Duration, 0, 2.0f);
		}
	}
}

float URuntimeOcclusionCheckComponent::GetEffectiveSkyDistance() const
{
	return FMath::Max(SkyDistance, 1.0f);
}

void URuntimeOcclusionCheckComponent::EnsureCaptureRig()
{
	// ClampMin keeps the details panel honest, but CubemapResolution is BlueprintReadWrite and can be
	// written from anywhere, so the render target size is guarded here too.
	const int32 DesiredResolution = FMath::Max(1, CubemapResolution);

	if (!FMath::IsNearlyEqual(CachedRigSkyDistance, GetEffectiveSkyDistance()))
	{
		// MaxViewDistanceOverride is set once in the constructor, from the default SkyDistance. Without
		// this the captures would keep culling at that default while FCubeDepthSyncReadback /
		// FCubeDepthAsyncReadback compare against the edited SkyDistance.
		//
		// MaxViewDistanceOverride is only a culling distance here, not a projection far clip: that needs
		// bFiniteFarPlane as well (Renderer/Private/SceneCaptureRendering.cpp), which this rig does not
		// set, so the projection keeps its default reversed-Z infinite far plane and a texel with nothing
		// drawn in it reads as infinitely far -- open, whatever the threshold is. What the two values must
		// satisfy is therefore culling distance >= threshold: let the culling distance fall below it and
		// the geometry in the gap is culled away, reads as open, and the owner drifts open with nothing
		// logged. Keeping them equal is simply the choice that wastes nothing.
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(FaceCaptures[FaceIndex], GetEffectiveSkyDistance());
		}
		CachedRigSkyDistance = GetEffectiveSkyDistance();
	}

	if (CachedRigResolution != DesiredResolution)
	{
		// Deferred while a readback is in flight: its render command holds a raw pointer to the current
		// target's render resource, which replacing the target here would leave dangling. The next
		// trigger picks the change up once that request has drained.
		if (!bUseAsyncReadback || !AsyncReadback.IsRequestInFlight())
		{
			for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
			{
				FaceRenderTargets[FaceIndex] = FCubeFaceCaptureRig::CreateDepthRenderTarget(this, DesiredResolution);
				FaceCaptures[FaceIndex]->TextureTarget = FaceRenderTargets[FaceIndex];
			}
			CachedRigResolution = DesiredResolution;
		}
	}
}

void URuntimeOcclusionCheckComponent::ApplyCaptureBlacklist()
{
	FCubeFaceCaptureRig::ApplyBlacklistToAllFaces(FaceCaptures, BlacklistActors, bHideParticles, bHideFoliage, bHideSkeletalMeshes, bHideTranslucency, bHideDecals);
}
