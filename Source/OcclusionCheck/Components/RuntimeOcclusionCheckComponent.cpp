// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Components/RuntimeOcclusionCheckComponent.h"
#include "CubeDepth/CubeFaceCaptureRig.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/Canvas.h"
#include "Debug/DebugDrawService.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "RenderingThread.h"

URuntimeOcclusionCheckComponent::URuntimeOcclusionCheckComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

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

	ApplyCaptureBlacklist();

	TriggerCapture(GetComponentLocation());

	TransformUpdated.AddUObject(this, &URuntimeOcclusionCheckComponent::OnCaptureTransformUpdated);

	StartSampling();

	DebugDrawHandle = UDebugDrawService::Register(TEXT("Game"), FDebugDrawDelegate::CreateUObject(this, &URuntimeOcclusionCheckComponent::OnDebugDraw));
}

void URuntimeOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UDebugDrawService::Unregister(DebugDrawHandle);
	StopSampling();
	TransformUpdated.RemoveAll(this);

	if (AsyncReadback.IsRequestInFlight())
	{
		FlushRenderingCommands();
	}

	Super::EndPlay(EndPlayReason);
}

void URuntimeOcclusionCheckComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	PumpReadback();
}

void URuntimeOcclusionCheckComponent::OnCaptureTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	if (!bInitialPrimeComplete)
	{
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
	EnqueueCapture(CurrentLocation);

	PumpReadback();
}

void URuntimeOcclusionCheckComponent::EnqueueCapture(const FVector& CurrentLocation)
{
	DrawDebugCapturePoint();

	LastCaptureLocation = CurrentLocation;

	EnsureCaptureRig();

	FaceCaptures[NextFaceToCapture]->CaptureScene();
	PendingFaceQueue.AddUnique(NextFaceToCapture);
	NextFaceToCapture = (NextFaceToCapture + 1) % NumCubeFaces;
}

ICubeDepthReadback& URuntimeOcclusionCheckComponent::GetActiveReadback()
{
	const bool bAsyncPath = bUseAsyncReadback || AsyncReadback.IsRequestInFlight();

	return bAsyncPath ? static_cast<ICubeDepthReadback&>(AsyncReadback) : static_cast<ICubeDepthReadback&>(SyncReadback);
}

void URuntimeOcclusionCheckComponent::ConsumeReadyResult()
{
	ICubeDepthReadback& Readback = GetActiveReadback();

	Readback.Poll();

	if (Readback.HasResult())
	{
		ApplySample(Readback.TakeResult());
	}
}

void URuntimeOcclusionCheckComponent::PumpReadback()
{
	ConsumeReadyResult();

	ICubeDepthReadback& Readback = GetActiveReadback();

	if (!Readback.IsRequestInFlight() && PendingFaceQueue.Num() > 0)
	{
		const int32 FaceIndex = PendingFaceQueue[0];
		PendingFaceQueue.RemoveAt(0);
		Readback.RequestFace(FaceIndex, FaceRenderTargets[FaceIndex], GetEffectiveSkyDistance(), /*bBuildMask=*/bShowDebug, Aggregator);
	}

	SetComponentTickEnabled(Readback.IsRequestInFlight() || Readback.HasResult() || PendingFaceQueue.Num() > 0);
}

void URuntimeOcclusionCheckComponent::ApplySample(const FCubeOcclusionSample& Sample)
{
	RawOcclusion = 1.0f - Sample.OpenFraction;
	UpdateDebugMaskTexture(Sample);

	if (!bInitialPrimeComplete)
	{
		++PrimeFacesCompleted;
		if (PrimeFacesCompleted >= NumCubeFaces)
		{
			bInitialPrimeComplete = true;
		}
		else if (PendingFaceQueue.Num() == 0 && !AsyncReadback.IsRequestInFlight())
		{
			EnqueueCapture(GetComponentLocation());
		}
	}
}

void URuntimeOcclusionCheckComponent::UpdateDebugMaskTexture(const FCubeOcclusionSample& Sample)
{
	if (!bShowDebug)
	{
		return;
	}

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

float URuntimeOcclusionCheckComponent::SampleRawOcclusion()
{
	return RawOcclusion;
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
	const int32 DesiredResolution = FMath::Max(1, CubemapResolution);

	if (!FMath::IsNearlyEqual(CachedRigSkyDistance, GetEffectiveSkyDistance()))
	{
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(FaceCaptures[FaceIndex], GetEffectiveSkyDistance());
		}
		CachedRigSkyDistance = GetEffectiveSkyDistance();
	}

	if (CachedRigResolution != DesiredResolution)
	{
		if (!AsyncReadback.IsRequestInFlight())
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

#if WITH_EDITOR
void URuntimeOcclusionCheckComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	ApplyCaptureBlacklist();
}
#endif
