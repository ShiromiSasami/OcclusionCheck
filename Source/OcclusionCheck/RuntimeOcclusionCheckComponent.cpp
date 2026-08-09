// Copyright Epic Games, Inc. All Rights Reserved.

#include "RuntimeOcclusionCheckComponent.h"
#include "CubeDepthSyncReadback.h"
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
#include "Math/RotationMatrix.h"

DEFINE_LOG_CATEGORY(LogRuntimeOcclusion);

namespace
{
	// Forward/up per ECubeFace index (0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z), matching
	// SceneCaptureRendering.cpp's CalcCubeFaceTransform so the 6 fixed-rotation 2D captures line up
	// exactly with the FaceIndex convention used by FCubeDepthFaceReduction.
	const FVector GFaceForward[6] = {
		FVector(1.0f, 0.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f),
		FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, -1.0f, 0.0f),
		FVector(0.0f, 0.0f, 1.0f), FVector(0.0f, 0.0f, -1.0f)
	};
	const FVector GFaceUp[6] = {
		FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f),
		FVector(0.0f, 0.0f, -1.0f), FVector(0.0f, 0.0f, 1.0f),
		FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f)
	};
}

URuntimeOcclusionCheckComponent::URuntimeOcclusionCheckComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	FaceCaptures[0] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_PosX"));
	FaceCaptures[1] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_NegX"));
	FaceCaptures[2] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_PosY"));
	FaceCaptures[3] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_NegY"));
	FaceCaptures[4] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_PosZ"));
	FaceCaptures[5] = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("DepthCapture_NegZ"));

	for (int32 FaceIndex = 0; FaceIndex < 6; ++FaceIndex)
	{
		FaceCaptures[FaceIndex]->CaptureSource = SCS_SceneDepth;
		FaceCaptures[FaceIndex]->bCaptureEveryFrame = false;
		FaceCaptures[FaceIndex]->bCaptureOnMovement = false;
		FaceCaptures[FaceIndex]->MaxViewDistanceOverride = SkyDistance;
		FaceCaptures[FaceIndex]->FOVAngle = 90.0f;
	}
}

void URuntimeOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	for (int32 FaceIndex = 0; FaceIndex < 6; ++FaceIndex)
	{
		FaceCaptures[FaceIndex]->AttachToComponent(this, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		FaceCaptures[FaceIndex]->SetUsingAbsoluteRotation(true);
		FaceCaptures[FaceIndex]->SetWorldRotation(FRotationMatrix::MakeFromXZ(GFaceForward[FaceIndex], GFaceUp[FaceIndex]).Rotator());

		FaceRenderTargets[FaceIndex] = NewObject<UTextureRenderTarget2D>(this);
		FaceRenderTargets[FaceIndex]->InitCustomFormat(CubemapResolution, CubemapResolution, PF_R32_FLOAT, false);
		FaceCaptures[FaceIndex]->TextureTarget = FaceRenderTargets[FaceIndex];
	}

	ApplyCaptureBlacklist();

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

	if (!bUseAsyncReadback)
	{
		return;
	}

	AsyncReadback.Poll();

	if (AsyncReadback.HasResult())
	{
		ConsumeSample(AsyncReadback.TakeResult());
		StartNextAsyncReadback();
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

	if (bCaptureAllFacesPerTrigger)
	{
		for (int32 FaceIndex = 0; FaceIndex < 6; ++FaceIndex)
		{
			FaceCaptures[FaceIndex]->CaptureScene();
			PendingFaceQueue.AddUnique(FaceIndex);
		}
	}
	else
	{
		FaceCaptures[NextFaceToCapture]->CaptureScene();
		PendingFaceQueue.AddUnique(NextFaceToCapture);
		NextFaceToCapture = (NextFaceToCapture + 1) % 6;
	}

	if (bUseAsyncReadback)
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
			FCubeDepthSyncReadback::SampleFace(FaceRenderTargets[FaceIndex], FaceIndex, SkyDistance, /*bBuildMask=*/true, Aggregator);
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
	AsyncReadback.RequestFaceReadback(FaceIndex, FaceRenderTargets[FaceIndex], SkyDistance, /*bBuildMask=*/true, Aggregator);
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
		if (PrimeFacesCompleted >= 6)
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
	if (Sample.MaskWidth <= 0 || Sample.MaskHeight <= 0)
	{
		return;
	}

	if (DebugMaskTexture == nullptr || DebugMaskTexture->GetSizeX() != Sample.MaskWidth || DebugMaskTexture->GetSizeY() != Sample.MaskHeight)
	{
		DebugMaskTexture = UTexture2D::CreateTransient(Sample.MaskWidth, Sample.MaskHeight, PF_B8G8R8A8);
		DebugMaskTexture->Filter = TF_Nearest;
		DebugMaskTexture->UpdateResource();
	}

	const int32 PixelCount = Sample.MaskWidth * Sample.MaskHeight;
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

	const float CellWidth = DebugMaskDisplaySize.X / 4.0f;
	const float CellHeight = DebugMaskDisplaySize.Y / 3.0f;
	for (int32 Col = 1; Col < 4; ++Col)
	{
		const float X = OriginX + Col * CellWidth;
		Canvas->K2_DrawLine(FVector2D(X, OriginY), FVector2D(X, OriginY + DebugMaskDisplaySize.Y), 1.0f, FLinearColor::Black);
	}
	for (int32 Row = 1; Row < 3; ++Row)
	{
		const float Y = OriginY + Row * CellHeight;
		Canvas->K2_DrawLine(FVector2D(OriginX, Y), FVector2D(OriginX + DebugMaskDisplaySize.X, Y), 1.0f, FLinearColor::Black);
	}

	Canvas->SetDrawColor(FColor::White);
	Canvas->DrawText(GEngine->GetSmallFont(), TEXT("Occlusion Mask (green=open, red=occluded)"), OriginX, OriginY - 16.0f);
}

void URuntimeOcclusionCheckComponent::UpdateSmoothing()
{
	OcclusionRatio = FMath::FInterpTo(OcclusionRatio, RawOcclusion, SampleInterval, SmoothingSpeed);

	UE_LOG(LogRuntimeOcclusion, Verbose, TEXT("OcclusionRatio=%.2f bIsEnclosed=%d"), OcclusionRatio, bIsEnclosed);

	const bool bNewEnclosed = (OcclusionRatio >= EnclosedThreshold) ? true : (OcclusionRatio <= OpenThreshold ? false : bIsEnclosed);
	if (bNewEnclosed != bIsEnclosed)
	{
		bIsEnclosed = bNewEnclosed;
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

	for (int32 FaceIndex = 0; FaceIndex < 6; ++FaceIndex)
	{
		if (FaceCaptures[FaceIndex] != nullptr)
		{
			DrawDebugCoordinateSystem(GetWorld(), Location, FaceCaptures[FaceIndex]->GetComponentRotation(), 50.0f, false, Duration, 0, 2.0f);
		}
	}
}

void URuntimeOcclusionCheckComponent::ApplyCaptureBlacklist()
{
	for (int32 FaceIndex = 0; FaceIndex < 6; ++FaceIndex)
	{
		FaceCaptures[FaceIndex]->HiddenActors = BlacklistActors;
		FaceCaptures[FaceIndex]->ShowFlags.SetParticles(!bHideParticles);
		FaceCaptures[FaceIndex]->ShowFlags.SetInstancedFoliage(!bHideFoliage);
		FaceCaptures[FaceIndex]->ShowFlags.SetSkeletalMeshes(!bHideSkeletalMeshes);
		FaceCaptures[FaceIndex]->ShowFlags.SetTranslucency(!bHideTranslucency);
		FaceCaptures[FaceIndex]->ShowFlags.SetDecals(!bHideDecals);
	}
}
