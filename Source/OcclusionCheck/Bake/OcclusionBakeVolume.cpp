// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Bake/OcclusionBakeVolume.h"
#include "Bake/OcclusionBakeData.h"
#include "Bake/OcclusionBakeGrid.h"
#include "CubeDepth/CubeFaceCaptureRig.h"
#include "CubeDepth/CubeFaceAggregator.h"
#include "CubeDepth/CubeDepthSyncReadback.h"
#include "Components/SceneComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"

DEFINE_LOG_CATEGORY(LogOcclusionBake);

namespace
{
	/** ベイクを許可する最大サンプル点数。 */
	constexpr int32 MaxBakeSampleCount = 50000;

	/** デバッグ描画を行う最大サンプル点数。 */
	constexpr int32 MaxDebugDrawSampleCount = 5000;

	/** ベイク進捗ログを出す間隔(サンプル数)。 */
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

	const FOcclusionBakeGridLayout Layout = FOcclusionBakeGridLayout::FromBounds(Bounds.Origin, Bounds.BoxExtent, TargetGridSpacing);
	const int32 SampleCount = Layout.PointCount();
	if (SampleCount > MaxDebugDrawSampleCount)
	{
		if (SampleCount != LastLoggedOverCapSampleCount)
		{
			LastLoggedOverCapSampleCount = SampleCount;
			UE_LOG(LogOcclusionBake, Warning, TEXT("bShowDebugGrid: sample count (%d) exceeds the debug-draw point limit (%d) -- only the bounds box is shown, no sample points. Increase TargetGridSpacing (currently %.1f) or shrink the volume to preview sample points."), SampleCount, MaxDebugDrawSampleCount, TargetGridSpacing);
		}
		return;
	}

	const bool bHasBakedData = BakeDataAsset != nullptr && BakeDataAsset->IsValidGrid();

	Layout.ForEachPoint([&](const FIntVector& Coordinate, const FVector& GridPoint)
	{
		FColor PointColor = FColor::Yellow;
		if (bHasBakedData)
		{
			const float OpenFraction = BakeDataAsset->SampleOpenFraction(GridPoint);
			PointColor = FColor::MakeRedToGreenColorFromScalar(OpenFraction);
		}

		DrawDebugPoint(GetWorld(), GridPoint, 4.0f, PointColor, false, -1.0f, 0);
	});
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
	const FBoxSphereBounds Bounds = GetBounds();
	return FOcclusionBakeGridLayout::FromBounds(Bounds.Origin, Bounds.BoxExtent, TargetGridSpacing).PointCount();
}

void AOcclusionBakeVolume::EnsureCaptureRig()
{
	const int32 DesiredResolution = FMath::Max(1, CubemapResolution);

	if (!bCaptureRigReady)
	{
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			FaceCaptures[FaceIndex] = NewObject<USceneCaptureComponent2D>(this, MakeUniqueObjectName(this, USceneCaptureComponent2D::StaticClass(), TEXT("BakeCapture")));
			FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(FaceCaptures[FaceIndex], GetEffectiveSkyDistance());
			FaceCaptures[FaceIndex]->RegisterComponent();
			FCubeFaceCaptureRig::AttachAndOrientFaceCapture(FaceCaptures[FaceIndex], CaptureAnchor, FaceIndex);
		}
		CachedRigSkyDistance = GetEffectiveSkyDistance();
		bCaptureRigReady = true;
	}
	else if (!FMath::IsNearlyEqual(CachedRigSkyDistance, GetEffectiveSkyDistance()))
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
}

bool AOcclusionBakeVolume::CheckBakePreconditions() const
{
	if (BakeDataAsset == nullptr)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: BakeDataAsset is not assigned."));
		return false;
	}

	if (GetWorld() == nullptr)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: volume is not in a world."));
		return false;
	}

	const FBoxSphereBounds Bounds = GetBounds();
	if (Bounds.BoxExtent.X <= 0.0f || Bounds.BoxExtent.Y <= 0.0f || Bounds.BoxExtent.Z <= 0.0f)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: volume bounds must be greater than zero on all axes."));
		return false;
	}

	if (TargetGridSpacing <= 0.0f)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: TargetGridSpacing must be greater than zero."));
		return false;
	}

	const int32 SampleCount = EstimateSampleCount();
	if (SampleCount > MaxBakeSampleCount)
	{
		UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: grid too large (%d samples, limit %d) -- increase TargetGridSpacing or shrink the volume"), SampleCount, MaxBakeSampleCount);
		return false;
	}

	return true;
}

void AOcclusionBakeVolume::BakeOcclusion()
{
	if (!CheckBakePreconditions())
	{
		return;
	}

	const FBoxSphereBounds Bounds = GetBounds();
	const FOcclusionBakeGridLayout Layout = FOcclusionBakeGridLayout::FromBounds(Bounds.Origin, Bounds.BoxExtent, TargetGridSpacing);
	const int32 SampleCount = Layout.PointCount();

	// CheckBakePreconditionsで点数をMaxBakeSampleCount以下に抑えているので、BeginBakeの確保は失敗しない。
	BakeDataAsset->BeginBake(Layout.Origin, Layout.CellSize, Layout.Dimensions);

	EnsureCaptureRig();

	const FVector AnchorRelativeLocationBeforeBake = CaptureAnchor->GetRelativeLocation();

	int32 SamplesTaken = 0;

	Layout.ForEachPoint([&](const FIntVector& Coordinate, const FVector& GridPoint)
	{
		CaptureAnchor->SetWorldLocation(GridPoint);

		FCubeFaceAggregator Aggregator;
		for (int32 FaceIndex = 0; FaceIndex < NumCubeFaces; ++FaceIndex)
		{
			FaceCaptures[FaceIndex]->CaptureScene();
			FCubeDepthSyncReadback::SampleFace(FaceRenderTargets[FaceIndex], FaceIndex, GetEffectiveSkyDistance(), /*bBuildMask=*/false, Aggregator);
		}

		BakeDataAsset->WriteSample(Coordinate, Aggregator.GetSample().OpenFraction);

		++SamplesTaken;
		if (SamplesTaken % BakeProgressLogInterval == 0)
		{
			UE_LOG(LogOcclusionBake, Log, TEXT("Baking... %d/%d"), SamplesTaken, SampleCount);
		}
	});

	CaptureAnchor->SetRelativeLocation(AnchorRelativeLocationBeforeBake);

	BakeDataAsset->EndBake();

	UE_LOG(LogOcclusionBake, Log, TEXT("Bake complete: %d samples (%dx%dx%d grid). Save the level and the BakeDataAsset to persist the results."),
		SampleCount, Layout.Dimensions.X, Layout.Dimensions.Y, Layout.Dimensions.Z);
}
