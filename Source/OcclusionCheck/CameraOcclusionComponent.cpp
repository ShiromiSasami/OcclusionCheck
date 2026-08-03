// Copyright Epic Games, Inc. All Rights Reserved.

#include "CameraOcclusionComponent.h"
#include "CubeDepthReadback.h"
#include "Components/SceneCaptureComponentCube.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Engine/Texture2D.h"
#include "Engine/Canvas.h"
#include "Debug/DebugDrawService.h"
#include "DrawDebugHelpers.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Engine/Engine.h"

DEFINE_LOG_CATEGORY(LogCameraOcclusion);

UCameraOcclusionComponent::UCameraOcclusionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	DepthCapture = CreateDefaultSubobject<USceneCaptureComponentCube>(TEXT("DepthCapture"));
	DepthCapture->CaptureSource = SCS_SceneDepth;
	DepthCapture->bCaptureEveryFrame = false;
	DepthCapture->bCaptureOnMovement = false;
	DepthCapture->MaxViewDistanceOverride = SkyDistance;
}

void UCameraOcclusionComponent::BeginPlay()
{
	Super::BeginPlay();

	DepthCapture->AttachToComponent(this, FAttachmentTransformRules::SnapToTargetNotIncludingScale);

	DepthRenderTarget = NewObject<UTextureRenderTargetCube>(this);
	DepthRenderTarget->Init(CubemapResolution, PF_R32_FLOAT);
	DepthCapture->TextureTarget = DepthRenderTarget;

	CaptureAndReadback(GetComponentLocation());

	DepthCapture->TransformUpdated.AddUObject(this, &UCameraOcclusionComponent::OnCaptureTransformUpdated);

	GetWorld()->GetTimerManager().SetTimer(SampleTimerHandle, this, &UCameraOcclusionComponent::UpdateSmoothing, SampleInterval, true);

	DebugDrawHandle = UDebugDrawService::Register(TEXT("Game"), FDebugDrawDelegate::CreateUObject(this, &UCameraOcclusionComponent::OnDebugDraw));
}

void UCameraOcclusionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UDebugDrawService::Unregister(DebugDrawHandle);
	GetWorld()->GetTimerManager().ClearTimer(SampleTimerHandle);
	DepthCapture->TransformUpdated.RemoveAll(this);

	Super::EndPlay(EndPlayReason);
}

void UCameraOcclusionComponent::OnCaptureTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	const FVector CurrentLocation = UpdatedComponent->GetComponentLocation();

	if (FVector::Dist(CurrentLocation, LastCaptureLocation) >= MinCaptureMoveDistance)
	{
		CaptureAndReadback(CurrentLocation);
	}
}

void UCameraOcclusionComponent::CaptureAndReadback(const FVector& CurrentLocation)
{
	DepthCapture->CaptureScene();
	LastCaptureLocation = CurrentLocation;

	const FCubeOcclusionSample Sample = FCubeDepthReadback::Sample(DepthCapture->TextureTarget, SkyDistance, /*bBuildMask=*/true);
	RawOcclusion = 1.0f - Sample.OpenFraction;

	UpdateDebugMaskTexture(Sample);
}

void UCameraOcclusionComponent::UpdateDebugMaskTexture(const FCubeOcclusionSample& Sample)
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

void UCameraOcclusionComponent::OnDebugDraw(UCanvas* Canvas, APlayerController* PC)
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

void UCameraOcclusionComponent::UpdateSmoothing()
{
	OcclusionRatio = FMath::FInterpTo(OcclusionRatio, RawOcclusion, SampleInterval, SmoothingSpeed);

	UE_LOG(LogCameraOcclusion, Verbose, TEXT("OcclusionRatio=%.2f bIsEnclosed=%d"), OcclusionRatio, bIsEnclosed);

	const bool bNewEnclosed = (OcclusionRatio >= EnclosedThreshold) ? true : (OcclusionRatio <= OpenThreshold ? false : bIsEnclosed);
	if (bNewEnclosed != bIsEnclosed)
	{
		bIsEnclosed = bNewEnclosed;
		UE_LOG(LogCameraOcclusion, Log, TEXT("Enclosure state changed: %s"), bIsEnclosed ? TEXT("Enclosed") : TEXT("Open"));
		OnEnclosureStateChanged.Broadcast(bIsEnclosed);
	}

	if (bShowDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(reinterpret_cast<uint64>(this), SampleInterval * 1.5f, FColor::Cyan,
			FString::Printf(TEXT("OcclusionRatio=%.2f  %s"), OcclusionRatio, bIsEnclosed ? TEXT("ENCLOSED") : TEXT("OPEN")));
	}

	DrawDebugCapturePoint();
}

void UCameraOcclusionComponent::DrawDebugCapturePoint()
{
	if (!bShowDebug || DepthCapture == nullptr)
	{
		return;
	}

	const FVector Location = DepthCapture->GetComponentLocation();
	const FRotator Rotation = DepthCapture->GetComponentRotation();
	const float Duration = SampleInterval * 1.5f;

	DrawDebugSphere(GetWorld(), Location, 15.0f, 12, FColor::Yellow, false, Duration, 0, 1.5f);
	DrawDebugCoordinateSystem(GetWorld(), Location, Rotation, 50.0f, false, Duration, 0, 2.0f);
}
