// Copyright Epic Games, Inc. All Rights Reserved.

#include "Bake/OcclusionBakeVolume.h"
#include "Bake/OcclusionBakeData.h"
#include "Bake/OcclusionBakeGrid.h"
#include "CubeDepth/CubeFaceCaptureRig.h"
#include "CubeDepth/CubeFaceAggregator.h"
#include "CubeDepth/CubeDepthSyncReadback.h"
#include "CubeDepth/CubeOcclusionSample.h"
#include "Components/SceneComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"

DEFINE_LOG_CATEGORY(LogOcclusionBake);

namespace
{
	// One sample costs six scene captures and six blocking readbacks, so an oversized grid is refused up
	// front instead of being started and abandoned partway through.
	constexpr int32 MaxBakeSampleCount = 50000;

	// The debug preview redraws every point every Tick, so it gives up far earlier than a bake does.
	constexpr int32 MaxDebugDrawSampleCount = 5000;

	// A bake is a long blocking sweep with no progress dialog (the module has no UnrealEd dependency),
	// so the log is the only sign it is still moving.
	constexpr int32 BakeProgressLogInterval = 100;
}

AOcclusionBakeVolume::AOcclusionBakeVolume()
{
	PrimaryActorTick.bCanEverTick = true;

	CaptureAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("CaptureAnchor"));
	CaptureAnchor->SetupAttachment(RootComponent);
}

void AOcclusionBakeVolume::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bShowDebugGrid)
	{
		return;
	}

	const FBoxSphereBounds Bounds = GetBounds();
	DrawDebugBox(GetWorld(), Bounds.Origin, Bounds.BoxExtent, FColor::Green, false, -1.0f, 0, 2.0f);

	// Derived once and shared with the draw loop below rather than going through EstimateSampleCount(),
	// which would take its own GetBounds(): the count that decides whether to draw and the dimensions that
	// decide what to draw should be the same grid by construction, not by both happening to be current.
	const FIntVector Dimensions = OcclusionBakeGrid::ComputeDimensions(Bounds.BoxExtent, TargetGridSpacing);
	const int32 SampleCount = OcclusionBakeGrid::SaturatingPointCount(Dimensions);
	if (SampleCount > MaxDebugDrawSampleCount)
	{
		if (SampleCount != LastLoggedOverCapSampleCount)
		{
			LastLoggedOverCapSampleCount = SampleCount;
			UE_LOG(LogOcclusionBake, Warning, TEXT("bShowDebugGrid: sample count (%d) exceeds the debug-draw point limit (%d) -- only the bounds box is shown, no sample points. Increase TargetGridSpacing (currently %.1f) or shrink the volume to preview sample points."), SampleCount, MaxDebugDrawSampleCount, TargetGridSpacing);
		}
		return;
	}

	const FVector GridOrigin = Bounds.Origin - Bounds.BoxExtent;
	const FVector CellSize = OcclusionBakeGrid::ComputeCellSize(Dimensions, Bounds.BoxExtent, TargetGridSpacing);
	// IsValidGrid() rather than bIsBaked: SampleOpenFraction() below answers through that same gate and
	// degrades to 1.0 when it fails, so trusting the raw flag would paint every point green ("fully
	// open") for an asset that cannot actually be read, instead of falling back to the unbaked yellow.
	const bool bHasBakedData = BakeDataAsset != nullptr && BakeDataAsset->IsValidGrid();

	for (int32 Z = 0; Z < Dimensions.Z; ++Z)
	{
		for (int32 Y = 0; Y < Dimensions.Y; ++Y)
		{
			for (int32 X = 0; X < Dimensions.X; ++X)
			{
				const FVector GridPoint = GridOrigin + FVector(X * CellSize.X, Y * CellSize.Y, Z * CellSize.Z);

				FColor PointColor = FColor::Yellow;
				if (bHasBakedData)
				{
					const float OpenFraction = BakeDataAsset->SampleOpenFraction(GridPoint);
					PointColor = FColor::MakeRedToGreenColorFromScalar(OpenFraction);
				}

				DrawDebugPoint(GetWorld(), GridPoint, 4.0f, PointColor, false, -1.0f, 0);
			}
		}
	}
}

bool AOcclusionBakeVolume::ShouldTickIfViewportsOnly() const
{
	return bShowDebugGrid;
}

float AOcclusionBakeVolume::GetEffectiveSkyDistance() const
{
	return FMath::Max(SkyDistance, 1.0f);
}

int32 AOcclusionBakeVolume::EstimateSampleCount() const
{
	return OcclusionBakeGrid::SaturatingPointCount(OcclusionBakeGrid::ComputeDimensions(GetBounds().BoxExtent, TargetGridSpacing));
}

void AOcclusionBakeVolume::EnsureCaptureRig()
{
	const int32 DesiredResolution = FMath::Max(1, CubemapResolution);

	if (bCaptureRigReady)
	{
		// The rig is built once and kept across bakes, so CubemapResolution / SkyDistance edits made in
		// between would otherwise never reach it -- leaving the render targets at the old size and
		// MaxViewDistanceOverride at the old culling distance while BakeOcclusion feeds the *new*
		// SkyDistance to FCubeDepthSyncReadback::SampleFace as the open-sky threshold. A culling distance
		// below the threshold bakes the geometry in the gap as open: it is culled, so nothing is drawn
		// there and those texels read as infinitely far. The two are kept equal for that reason.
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
			for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
			{
				FaceRenderTargets[FaceIndex] = FCubeFaceCaptureRig::CreateDepthRenderTarget(this, DesiredResolution);
				FaceCaptures[FaceIndex]->TextureTarget = FaceRenderTargets[FaceIndex];
			}
			CachedRigResolution = DesiredResolution;
		}

		FCubeFaceCaptureRig::ApplyBlacklistToAllFaces(FaceCaptures, BlacklistActors, bHideParticles, bHideFoliage, bHideSkeletalMeshes, bHideTranslucency, bHideDecals);
		return;
	}

	for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
	{
		FaceCaptures[FaceIndex] = NewObject<USceneCaptureComponent2D>(this, MakeUniqueObjectName(this, USceneCaptureComponent2D::StaticClass(), TEXT("BakeCapture")));
		FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(FaceCaptures[FaceIndex], GetEffectiveSkyDistance());
		FaceCaptures[FaceIndex]->RegisterComponent();
		FCubeFaceCaptureRig::AttachAndOrientFaceCapture(FaceCaptures[FaceIndex], CaptureAnchor, FaceIndex);

		FaceRenderTargets[FaceIndex] = FCubeFaceCaptureRig::CreateDepthRenderTarget(this, DesiredResolution);
		FaceCaptures[FaceIndex]->TextureTarget = FaceRenderTargets[FaceIndex];
	}

	FCubeFaceCaptureRig::ApplyBlacklistToAllFaces(FaceCaptures, BlacklistActors, bHideParticles, bHideFoliage, bHideSkeletalMeshes, bHideTranslucency, bHideDecals);
	CachedRigResolution = DesiredResolution;
	CachedRigSkyDistance = GetEffectiveSkyDistance();
	bCaptureRigReady = true;
}

void AOcclusionBakeVolume::BakeOcclusion()
{
	if (BakeDataAsset == nullptr)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: BakeDataAsset is not assigned."));
		return;
	}

	if (GetWorld() == nullptr)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: volume is not in a world."));
		return;
	}

	const FBoxSphereBounds Bounds = GetBounds();
	if (Bounds.BoxExtent.X <= 0.0f || Bounds.BoxExtent.Y <= 0.0f || Bounds.BoxExtent.Z <= 0.0f)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: volume bounds must be greater than zero on all axes."));
		return;
	}

	if (TargetGridSpacing <= 0.0f)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: TargetGridSpacing must be greater than zero."));
		return;
	}

	const int32 SampleCount = EstimateSampleCount();
	if (SampleCount > MaxBakeSampleCount)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: grid too large (%d samples, limit %d) -- increase TargetGridSpacing or shrink the volume"), SampleCount, MaxBakeSampleCount);
		return;
	}

	const FIntVector Dimensions = OcclusionBakeGrid::ComputeDimensions(Bounds.BoxExtent, TargetGridSpacing);
	const FVector GridOrigin = Bounds.Origin - Bounds.BoxExtent;
	const FVector CellSize = OcclusionBakeGrid::ComputeCellSize(Dimensions, Bounds.BoxExtent, TargetGridSpacing);

	BakeDataAsset->BeginBake(GridOrigin, CellSize, Dimensions);

	// BeginBake refuses grids it cannot address and reports that by zeroing its own Dimensions. Without
	// this check the loop below would still run every capture, WriteSample would discard all of them,
	// and EndBake would mark an empty grid as baked -- a long bake wasted and an asset that looks valid.
	if (BakeDataAsset->Dimensions != Dimensions)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: the bake data asset could not allocate a %dx%dx%d grid; aborting."),
			Dimensions.X, Dimensions.Y, Dimensions.Z);
		return;
	}

	EnsureCaptureRig();

	// CaptureAnchor is a non-transient child of the brush component, so wherever the sweep below leaves
	// it is what gets serialized into the level -- and that would be the last grid point, i.e. the far
	// corner of the volume. The actor would carry a permanent stray offset (with the six capture
	// components parked out there with it) and the level would be dirtied for no reason. Only the
	// capturing needs the anchor moved, so put it back once the sweep is done; the loop has no early
	// exit and nothing else moves the anchor, so saving it here is enough to cover every path out.
	const FVector AnchorRelativeLocationBeforeBake = CaptureAnchor->GetRelativeLocation();

	// SampleCount above is this same product, already computed by EstimateSampleCount() in 64-bit and
	// saturated. Recomputing it here as a plain int32 product would put two different answers to one
	// question in the same function, with only the cap check above keeping the weaker one honest.
	int32 SamplesTaken = 0;

	for (int32 Z = 0; Z < Dimensions.Z; ++Z)
	{
		for (int32 Y = 0; Y < Dimensions.Y; ++Y)
		{
			for (int32 X = 0; X < Dimensions.X; ++X)
			{
				const FVector GridPoint = GridOrigin + FVector(X * CellSize.X, Y * CellSize.Y, Z * CellSize.Z);
				CaptureAnchor->SetWorldLocation(GridPoint);

				FCubeFaceAggregator Aggregator;
				for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
				{
					FaceCaptures[FaceIndex]->CaptureScene();
					FCubeDepthSyncReadback::SampleFace(FaceRenderTargets[FaceIndex], FaceIndex, GetEffectiveSkyDistance(), /*bBuildMask=*/false, Aggregator);
				}

				BakeDataAsset->WriteSample(FIntVector(X, Y, Z), Aggregator.GetSample().OpenFraction);

				++SamplesTaken;
				if (SamplesTaken % BakeProgressLogInterval == 0)
				{
					UE_LOG(LogOcclusionBake, Log, TEXT("Baking... %d/%d"), SamplesTaken, SampleCount);
				}
			}
		}
	}

	CaptureAnchor->SetRelativeLocation(AnchorRelativeLocationBeforeBake);

	BakeDataAsset->EndBake();

	UE_LOG(LogOcclusionBake, Log, TEXT("Bake complete: %d samples (%dx%dx%d grid). Save the level and the BakeDataAsset to persist the results."),
		SampleCount, Dimensions.X, Dimensions.Y, Dimensions.Z);
}
