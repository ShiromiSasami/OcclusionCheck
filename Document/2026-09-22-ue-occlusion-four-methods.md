# UEで遮蔽率から屋内外を判定する4方式についてのメモ

アクタの周囲がどれだけ塞がれているかを 0〜1 の比率（遮蔽率）で測り、そこから「屋内にいる／屋外にいる」を決める仕組みのこと。リバーブの切り替え、雨や雪のパーティクル抑制、BGM の差し替えといった「屋内に入ったら何かを変える」処理の判定材料に使います。

**UE 5.8**
**C++20 / DX12 (SM6)**
**JetBrains Rider と Visual Studio 18 Community を併用（ビルドは MSVC 14.50.35737）**

[:contents]

## 遮蔽率による屋内外判定とは

「屋内かどうか」をトリガーボリュームで手置きすると、レベルが大きくなるほど置き忘れと貼り直しが増えます。かわりに、アクタの位置から周囲を測って連続値（遮蔽率）を出し、それをしきい値で二値化する、というのがここで扱う方式です。

遮蔽率は「自分を囲っている方向の割合」です。全方向が壁なら 1、完全な屋外なら 0 になります。測り方は何通りもあって、自分は4つ実装しました。

- **シーン深度キャプチャ** — 周囲6方向を深度だけでレンダリングして、遠くまで抜けているテクセルの割合を数える
- **自前ベイクグリッド** — 上をエディタで格子状に事前実行して、実行時は補間で引くだけにする
- **Lightmass プローブ** — ライティングビルドが既に焼いている sky bent normal を読む
- **スフィアトレース** — 球状に物理ラインレイを飛ばして、ぶつかった割合を数える

4つとも「生の遮蔽率を出す」ところだけが違って、その後の処理は完全に共通です。

## フロー

```mermaid
flowchart TD
    A["一定間隔で評価する"] --> B["生の遮蔽率を測る"]
    B --> C["前回の値へ滑らかに寄せる"]
    C --> D{"ヒステリシスの帯を跨いだ?"}
    D -->|"上端を超えた"| E["屋内に切り替える"]
    D -->|"下端を割った"| F["屋外に切り替える"]
    D -->|"帯の中"| G["前の状態を保つ"]
    E --> H["状態変化を通知する"]
    F --> H
```

ポイントは、生の値をそのまま二値化しないことです。素の遮蔽率はドアの前を歩くだけで跳ねるので、まず時間方向に慣らし、そのうえで「入る用」と「出る用」の2つのしきい値を使います。帯の中にいる間は前の状態を保つので、境界上で状態がバタつきません。

分岐している「生の遮蔽率を測る」だけが方式ごとに差し替わります。

```mermaid
flowchart LR
    A["周囲6方向の深度を撮る"] --> R["生の遮蔽率"]
    B["事前に焼いた格子を引く"] --> R
    C["ライティングビルドの副産物を読む"] --> R
    D["球状に飛ばしたレイの命中率"] --> R
```

同じ場所で測っても4つの値は一致しません。深度キャプチャは「見えるもの」を、トレースは「コリジョンのあるもの」を数えるので、コリジョンの無い装飾メッシュが多いレベルほど両者は離れます。しきい値は方式ごとに詰め直す前提で考えた方がいいです。

## 実装

### 環境構築

- **エンジン**: Unreal Engine 5.8（`OcclusionCheck.uproject` の `EngineAssociation`）
- **言語**: C++20（`/std:c++20`。`Intermediate/Build/**/*.rsp` の実際のコンパイル引数で確認）
- **グラフィックス API**: DirectX 12 / Shader Model 6（`Config/DefaultEngine.ini` の `DefaultGraphicsRHI_DX12` と `+D3D12TargetedShaderFormats=PCD3D_SM6`）
- **IDE**: JetBrains Rider と Visual Studio 18 Community を併用（コンパイラは MSVC 14.50.35737）
- **ビルド設定**: `DefaultBuildSettings = BuildSettingsVersion.V7` / `IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8`
- **依存モジュール**: `Core` / `CoreUObject` / `Engine` / `RHI` / `RenderCore`
- **プロジェクト固有の前提**: `r.AllowStaticLighting=False`。このプロジェクトは Lumen 前提なので、**既定では方式3（Lightmass プローブ）だけが何もしません**

ソースは責務ごとのサブフォルダに分けていて、モジュールルート相対で include し合っています。そのため `OcclusionCheck.Build.cs` に一行必要です。

```csharp
// Source/OcclusionCheck/OcclusionCheck.Build.cs
PublicIncludePaths.Add(ModuleDirectory);
```

これが無いとフラット配置のときだけ通っていた include が壊れます。`BuildSettingsVersion.V7` はレガシーな再帰 public include パスを落とすので、そこも効いてきます。

### 共通基盤 — 平滑化とヒステリシス

4方式が共有するのはここだけです。純粋な関数なのでワールドもアクタも要りません。

```cpp
// Source/OcclusionCheck/Shared/OcclusionSmoothing.h
struct OCCLUSIONCHECK_API FOcclusionSmoothing
{
	static bool UpdateRatioAndEnclosure(float RawOcclusion, float SampleInterval, float SmoothingSpeed,
		float EnclosedThreshold, float OpenThreshold, float& InOutOcclusionRatio, bool& InOutIsEnclosed);
};
```

実装はこれだけです。

```cpp
// Source/OcclusionCheck/Shared/OcclusionSmoothing.cpp
bool FOcclusionSmoothing::UpdateRatioAndEnclosure(float RawOcclusion, float SampleInterval, float SmoothingSpeed,
	float EnclosedThreshold, float OpenThreshold, float& InOutOcclusionRatio, bool& InOutIsEnclosed)
{
	InOutOcclusionRatio = FMath::FInterpTo(InOutOcclusionRatio, RawOcclusion, SampleInterval, SmoothingSpeed);

	const float UpperEdge = FMath::Max(EnclosedThreshold, OpenThreshold);
	const float LowerEdge = FMath::Min(EnclosedThreshold, OpenThreshold);

	const bool bNewEnclosed = (InOutOcclusionRatio >= UpperEdge) ? true : (InOutOcclusionRatio <= LowerEdge ? false : InOutIsEnclosed);
	if (bNewEnclosed != InOutIsEnclosed)
	{
		InOutIsEnclosed = bNewEnclosed;
		return true;
	}

	return false;
}
```

`Max` / `Min` で2つのしきい値を並べ直しているのが地味に効きます。`EnclosedThreshold < OpenThreshold` と逆に設定されると、帯が消えて単一しきい値に退化し、境界で状態がチャタリングします。しかも生のプロパティは範囲内に見えるので気づけません。並べ替えておけば、逆に入れられても「上下が入れ替わったヒステリシス」として振る舞います。

`SmoothingSpeed = 0` は `FInterpTo` の仕様でターゲットへ即座にスナップします。ヒステリシスだけ試したいときはこれで平滑化を殺せます。

状態変化の通知は別ヘッダに分けてあります。

```cpp
// Source/OcclusionCheck/Shared/EnclosureStateChanged.h
UDELEGATE()
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEnclosureStateChanged, bool, bIsEnclosed);
```

平滑化の実装ヘルパと、Blueprint がバインドする公開契約は別物なので、ファイルを分けています。4コンポーネントすべてがこれを `UPROPERTY(BlueprintAssignable)` で公開します。

各コンポーネントの `UpdateSmoothing()` は、生の値の作り方だけ違って残りは同型です。

```cpp
const bool bEnclosureChanged = FOcclusionSmoothing::UpdateRatioAndEnclosure(
	RawOcclusion, SampleInterval, SmoothingSpeed, EnclosedThreshold, OpenThreshold, OcclusionRatio, bIsEnclosed);

UE_LOG(LogRuntimeOcclusion, Verbose, TEXT("OcclusionRatio=%.2f bIsEnclosed=%d"), OcclusionRatio, bIsEnclosed);

if (bEnclosureChanged)
{
	UE_LOG(LogRuntimeOcclusion, Log, TEXT("Enclosure state changed: %s"), bIsEnclosed ? TEXT("Enclosed") : TEXT("Open"));
	OnEnclosureStateChanged.Broadcast(bIsEnclosed);
}
```

ログは更新**後**の両方の値を読みます。更新前の状態と更新後の比率を並べると、状態が変わったそのフレームだけ「Enclosure state changed」の行と矛盾した Verbose 行が出て、後から追いかけるときに混乱します。

### 方式1: シーン深度キャプチャ

周囲を6方向、深度だけでレンダリングして、遠くまで抜けているテクセルの割合を数えます。

**キャプチャリグを組む**

`ECubeFace` の並び（0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z）に固定します。エンジンの `SceneCaptureRendering.cpp` の `CalcCubeFaceTransform` と同じ順にしておくと、後段の畳み込みで悩まなくて済みます。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeFaceCaptureRig.cpp
const FVector GFaceForward[NumCubeFaces] = {
	FVector(1.0f, 0.0f, 0.0f), FVector(-1.0f, 0.0f, 0.0f),
	FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, -1.0f, 0.0f),
	FVector(0.0f, 0.0f, 1.0f), FVector(0.0f, 0.0f, -1.0f)
};
const FVector GFaceUp[NumCubeFaces] = {
	FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f),
	FVector(0.0f, 0.0f, -1.0f), FVector(0.0f, 0.0f, 1.0f),
	FVector(0.0f, 1.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f)
};

FRotator FCubeFaceCaptureRig::GetFaceRotation(int32 FaceIndex)
{
	return FRotationMatrix::MakeFromXZ(GFaceForward[FaceIndex], GFaceUp[FaceIndex]).Rotator();
}
```

キャプチャ側の設定は5行です。

```cpp
void FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(USceneCaptureComponent2D* Capture, float SkyDistance)
{
	if (Capture == nullptr)
	{
		return;
	}

	Capture->CaptureSource = SCS_SceneDepth;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->MaxViewDistanceOverride = SkyDistance;
	Capture->FOVAngle = 90.0f;
}
```

`bCaptureEveryFrame = false` にして、必要なときだけ `CaptureScene()` を明示的に呼びます。毎フレーム6面撮ると単純に重いです。

レンダーターゲットは `PF_R32_FLOAT` の正方形で作ります。

```cpp
UTextureRenderTarget2D* FCubeFaceCaptureRig::CreateDepthRenderTarget(UObject* Outer, int32 Resolution)
{
	if (Outer == nullptr || Resolution <= 0)
	{
		return nullptr;
	}

	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(Outer);
	RenderTarget->InitCustomFormat(Resolution, Resolution, PF_R32_FLOAT, false);
	return RenderTarget;
}
```

`nullptr` を返すのを正常な答えにしてあります。読み戻し側はターゲットが null の面をスキップして「未サンプル＝開放」の既定値のままにするので、リグの1面が作れなくても全体は動き続けます。

なおこの `UTextureRenderTarget2D` は `UPROPERTY(Transient)` で持つ生成物で、アセットではありません。型で呼ぶならレンダーターゲット、役割で呼ぶならコード中の名前どおり face target です。

**深度を読み戻す**

同期パスは素直です。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeDepthSyncReadback.cpp
TArray<FLinearColor> FaceDepth;
// RCM_MinMax reads raw values without remapping to [0,1], required for world-unit depth.
RTResource->ReadLinearColorPixels(FaceDepth, FReadSurfaceDataFlags(RCM_MinMax));

const int32 FaceSize = FMath::RoundToInt(FMath::Sqrt(static_cast<float>(FaceDepth.Num())));
if (!ensureMsgf(FaceSize > 0 && FaceSize * FaceSize == FaceDepth.Num(),
	TEXT("CubeDepthSyncReadback: expected a square face, got %d texels; skipping face %d."), FaceDepth.Num(), FaceIndex))
{
	return;
}

TArray<float> FaceDepthValues;
FaceDepthValues.Reserve(FaceDepth.Num());
for (const FLinearColor& Texel : FaceDepth)
{
	FaceDepthValues.Add(Texel.R);
}

Aggregator.SubmitFace(FaceDepthValues.GetData(), FaceSize, FaceIndex, SkyDistance, bBuildMask);
```

`RCM_MinMax` がないと [0,1] に正規化されてワールド単位の深度が取れません。ここを間違えると全部が「近い」扱いになります。

`FaceSize` を読み戻し結果から導いているので、正方形であることを実際に検算しています。7テクセルのような値が来ると `RoundToInt(Sqrt(7)) = 3` になり、後段が 9 テクセル読んで配列の外に出ます。

**テクセルを開放/遮蔽に畳む**

判定そのものは1行です。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeDepthFaceReduction.cpp
const bool bOpen = DepthTexels[TexelIndex] >= SkyDistance;
```

同じ `SkyDistance` がキャプチャ側の `MaxViewDistanceOverride` にも入ります。この二重の役割は後の「おまけ」で書きます。

デバッグ用に、6面を展開図（クロス）に並べたマスクも同時に作れるようにしてあります。配置テーブルはこうです。

```cpp
// Cross layout: col,row per FaceIndex (0=+X Left,1=-X Right,2=+Y Front,3=-Y Back,4=+Z Top,5=-Z Bottom)
static constexpr int32 FaceCellCol[NumCubeFaces] = { 0, 2, 1, 3, 1, 1 };
static constexpr int32 FaceCellRow[NumCubeFaces] = { 1, 1, 1, 1, 0, 2 };
static constexpr bool FaceFlipX[NumCubeFaces] = { true, true, true, true, true, true };
static constexpr bool FaceFlipY[NumCubeFaces] = { false, false, true, false, false, false };
static constexpr int32 FaceRotateCW[NumCubeFaces] = { 3, 1, 0, 0, 0, 0 };
static constexpr bool FacePostRotateFlipX[NumCubeFaces] = { true, true, false, true, false, false };
```

書き込む前にマスクの寸法を検算します。インデックスが `FaceSize` から計算されるので、別の `FaceSize` 用に確保されたマスクへ書くと配列の外に出ます（`TArray::operator[]` は Shipping で範囲検査しません）。

```cpp
const bool bWriteMask = bBuildMask && InOutSample.HasMaskForFaceSize(FaceSize);
```

この `HasMaskForFaceSize()` とクロス寸法の式は、フィールドを持っている構造体側に集約しました。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeOcclusionSample.h
inline constexpr int32 NumCubeFaces = 6;
inline constexpr int32 CubeCrossColumns = 4;
inline constexpr int32 CubeCrossRows = 3;

struct OCCLUSIONCHECK_API FCubeOcclusionSample
{
	float OpenFraction = 1.0f;

	TArray<FColor> MaskPixels;
	int32 MaskWidth = 0;
	int32 MaskHeight = 0;

	static constexpr int32 MaskWidthForFaceSize(int32 FaceSize) { return FaceSize * CubeCrossColumns; }
	static constexpr int32 MaskHeightForFaceSize(int32 FaceSize) { return FaceSize * CubeCrossRows; }

	bool HasConsistentMask() const
	{
		return MaskWidth > 0 && MaskHeight > 0 && MaskPixels.Num() == MaskWidth * MaskHeight;
	}

	bool HasMaskForFaceSize(int32 FaceSize) const
	{
		return MaskWidth == MaskWidthForFaceSize(FaceSize)
			&& MaskHeight == MaskHeightForFaceSize(FaceSize)
			&& HasConsistentMask();
	}

	void AllocateMask(int32 FaceSize) { /* 3フィールドを一緒に設定 */ }
	void ResetMask() { /* 3フィールドを一緒にクリア */ }
};
```

最初は「確保する側」と「検証する側」に `FaceSize * CubeCrossColumns` が別々に書いてありました。片方だけ直すと検証が常に false になり、**マスクが黙って一切描かれなくなります**。実際に定数を入れ替えて確かめたところ、ビルドは通ったままテストだけが落ちました。

**6面を集計する**

面ごとの開放テクセル数と総数を持って、提出のたびに全体の比率を出し直します。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeFaceAggregator.cpp
if (FaceIndex < 0 || FaceIndex >= NumCubeFaces)
{
	return;
}

if (DepthTexels == nullptr || FaceSize <= 0)
{
	return;
}

EnsureInitialized(FaceSize, bBuildMask);

int64 FaceOpenCount = 0;
int64 FaceTotalCount = 0;
FCubeDepthFaceReduction::ReduceFace(DepthTexels, FaceSize, FaceIndex, SkyDistance, bBuildMask, Sample, FaceOpenCount, FaceTotalCount);

OpenCountPerFace[FaceIndex] = FaceOpenCount;
TotalCountPerFace[FaceIndex] = FaceTotalCount;

int64 SumOpen = 0;
int64 SumTotal = 0;
for (int32 Face = 0; Face < NumCubeFaces; ++Face)
{
	SumOpen += OpenCountPerFace[Face];
	SumTotal += TotalCountPerFace[Face];
}
Sample.OpenFraction = (SumTotal > 0) ? static_cast<float>(SumOpen) / static_cast<float>(SumTotal) : 1.0f;
```

初期化でやっている「未提出の面を全開放として種を撒く」のが大事です。

```cpp
const int64 InitialTexelCount = static_cast<int64>(FaceSize) * FaceSize;
for (int32 Face = 0; Face < NumCubeFaces; ++Face)
{
	OpenCountPerFace[Face] = InitialTexelCount;
	TotalCountPerFace[Face] = InitialTexelCount;
}
```

これが無いと、BeginPlay 直後に1面しか撮れていない段階で「残り5面は 0/0」となり、屋外にいるのに一瞬 ENCLOSED と判定されます。`FaceSize` が変わったときは種ごと撒き直します。古いサイズのテクセル数が混ざると比率が狂うためです。

`FaceIndex` の範囲検査をここに置いているのは、ここが集計経路への唯一の入り口だからです。面ごとのカウント配列も畳み込み側の6本のテーブルも `FaceIndex` で素のインデックスを引くので、範囲外は固定長配列の外への書き込みになります。

**非同期リードバック**

`ReadLinearColorPixels()` は GPU を待つので、毎回の判定で呼ぶとゲームスレッドが止まります。1面ずつ `FRHIGPUTextureReadback` に載せる経路も用意しました。状態機械の要点は2つのフラグです。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeDepthAsyncReadback.h
// コピーコマンドが「発行できなかった」ことを知らせる。これが無いとフェンスが永久に signal されず、
// リクエストが in-flight のまま張り付いて以降の面が一切進まない。
bool bCopyEnqueueFailed = false;

// EnqueueCopy が実際に走ったことを知らせる。Poll() はこれを待ってから IsReady() を見る。
// 読back フェンスは EnqueueCopy の中でしかクリアされないので、先に見ると
// 「前回のコピーの signal 済みフェンス」を読んでしまう。
bool bCopyEnqueued = false;
```

2つ目が分かりにくいところです。`FRHIGPUTextureReadback::IsReady()` は前回のコピーのフェンスを見ている可能性があるので、「今回の `EnqueueCopy` が走った」ことを確認してからでないと意味を持ちません。

`Lock()` / `Unlock()` はレンダースレッド専用なので、`Poll()` は準備完了を見てから畳み込みごと1本のレンダーコマンドに入れます。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeDepthAsyncReadback.cpp
int32 RowPitchInPixels = 0;
const float* DepthTexels = static_cast<const float*>(Self->Readback->Lock(RowPitchInPixels));

if (DepthTexels != nullptr && ensureMsgf(RowPitchInPixels >= FaceSize, /* ... */))
{
	const float* ReduceSource = DepthTexels;
	TArray<float> TightRow;
	if (RowPitchInPixels > FaceSize)
	{
		// ステージングの行ピッチは GPU のアラインメントで広がっていることがあるので詰め直す
		TightRow.SetNumUninitialized(FaceSize * FaceSize);
		for (int32 Row = 0; Row < FaceSize; ++Row)
		{
			FMemory::Memcpy(TightRow.GetData() + Row * FaceSize, DepthTexels + Row * RowPitchInPixels, FaceSize * sizeof(float));
		}
		ReduceSource = TightRow.GetData();
	}

	Aggregator->SubmitFace(ReduceSource, FaceSize, FaceIndex, SkyDistance, bBuildMask);
}
```

行ピッチのパディングを踏むと、1行ずつずれた深度を読んで「なんとなくおかしい遮蔽率」になります。

**同期と非同期の切り替え**

`bUseAsyncReadback` は `BlueprintReadWrite` なので実行中に切り替えられます。切り替えの扱いに一箇所だけ非自明な判断があります。

```cpp
// Source/OcclusionCheck/Components/RuntimeOcclusionCheckComponent.cpp
if (bUseAsyncReadback || AsyncReadback.IsRequestInFlight())
{
	StartNextAsyncReadback();
}
else
{
	while (PendingFaceQueue.Num() > 0)
	{
		const int32 FaceIndex = PendingFaceQueue[0];
		PendingFaceQueue.RemoveAt(0);
		FCubeDepthSyncReadback::SampleFace(FaceRenderTargets[FaceIndex], FaceIndex, GetEffectiveSkyDistance(), /*bBuildMask=*/bShowDebug, Aggregator);
		ConsumeSample(Aggregator.GetSample());
	}
}
```

非同期を off にしても、**飛行中のリクエストがある間は非同期パスに留まります**。飛行中のレンダーコマンドはレンダースレッドから集計オブジェクトに書き込むので、同時にゲームスレッドから同じオブジェクトへ書くわけにはいきません。

同様に、`CubemapResolution` の変更によるレンダーターゲット差し替えも、飛行中は次のトリガーまで保留します。キューに入ったレンダーコマンドが現ターゲットのリソースを生ポインタで握っているためです。

### 方式2: 自前ベイクグリッド

方式1をエディタで格子状に実行して結果をアセットに焼き、実行時は補間で引くだけにします。**実行時はレンダラに一切触れない**ので、専用サーバーでも動きます。

**グリッドを決める**

格子の算術はアクタから切り出して自由関数にしてあります。ワールドもブラシも無しに検証できるようにするためです。

```cpp
// Source/OcclusionCheck/Bake/OcclusionBakeGrid.h
namespace OcclusionBakeGrid
{
	OCCLUSIONCHECK_API FIntVector ComputeDimensions(const FVector& Extent, float Spacing);
	OCCLUSIONCHECK_API FVector ComputeCellSize(const FIntVector& Dimensions, const FVector& Extent, float Spacing);
	OCCLUSIONCHECK_API int32 SaturatingPointCount(const FIntVector& Dimensions);
}
```

```cpp
// Source/OcclusionCheck/Bake/OcclusionBakeGrid.cpp
FIntVector ComputeDimensions(const FVector& Extent, float Spacing)
{
	const double SpacingD = Spacing > 0.0f ? Spacing : 1.0;

	auto AxisDimension = [SpacingD](double AxisExtent) -> int32
	{
		const double Count = FMath::Floor(2.0 * AxisExtent / SpacingD + 0.5) + 1.0;
		return static_cast<int32>(FMath::Clamp(Count, 1.0, static_cast<double>(MAX_int32)));
	};
	// X/Y/Z に適用
}

int32 SaturatingPointCount(const FIntVector& Dimensions)
{
	const int64 PointCount = static_cast<int64>(Dimensions.X) * Dimensions.Y * Dimensions.Z;
	return static_cast<int32>(FMath::Min<int64>(PointCount, MAX_int32));
}
```

丸めを double で済ませてからキャストしているのは、`FMath::RoundToInt` が範囲外で未定義動作になるからです。点数を int64 で掛けて飽和させているのは、**ラップした積が負になると上限判定をすり抜ける**からです。実際に素の int32 積に戻して試すと、`(46341, 46341, 1)` で `-2147479015` が返り、「5万点まで」のチェックを素通りしました。ビルドは普通に通ります。

**ベイクする**

ボリュームのブラシ境界をそのまま格子の範囲にします。別途 Extent プロパティは持ちません。

```cpp
// Source/OcclusionCheck/Bake/OcclusionBakeVolume.cpp
const FBoxSphereBounds Bounds = GetBounds();
const FIntVector Dimensions = OcclusionBakeGrid::ComputeDimensions(Bounds.BoxExtent, TargetGridSpacing);
const FVector GridOrigin = Bounds.Origin - Bounds.BoxExtent;
const FVector CellSize = OcclusionBakeGrid::ComputeCellSize(Dimensions, Bounds.BoxExtent, TargetGridSpacing);

BakeDataAsset->BeginBake(GridOrigin, CellSize, Dimensions);

if (BakeDataAsset->Dimensions != Dimensions)
{
	UE_LOG(LogOcclusionBake, Error, TEXT("BakeOcclusion: the bake data asset could not allocate a %dx%dx%d grid; aborting."),
		Dimensions.X, Dimensions.Y, Dimensions.Z);
	return;
}
```

`BeginBake` は確保できなかったことを「自分の Dimensions をゼロにする」ことで伝えます。ここを見ないと、以降のループが全キャプチャを実行したうえで `WriteSample` が全部捨て、`EndBake` が空の格子をベイク済みとして記録します。長時間のベイクが丸ごと無駄になって、しかもアセットは正常に見えます。

掃引の中身は、アンカーを動かして6面撮るだけです。

```cpp
const FVector AnchorRelativeLocationBeforeBake = CaptureAnchor->GetRelativeLocation();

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
		}
	}
}

CaptureAnchor->SetRelativeLocation(AnchorRelativeLocationBeforeBake);
```

最後にアンカーを戻すのを忘れると地味に困ります。`CaptureAnchor` は非 transient な子コンポーネントなので、掃引が終わった位置（＝ボリュームの隅）がそのままレベルにシリアライズされ、アクタが恒久的なずれを抱えてレベルが無駄に dirty になります。

**実行時に読む**

```cpp
// Source/OcclusionCheck/Bake/OcclusionBakeData.cpp
void UOcclusionBakeData::WriteSample(const FIntVector& GridCoord, float OpenFraction)
{
	const bool bCoordInRange =
		GridCoord.X >= 0 && GridCoord.X < Dimensions.X &&
		GridCoord.Y >= 0 && GridCoord.Y < Dimensions.Y &&
		GridCoord.Z >= 0 && GridCoord.Z < Dimensions.Z;

	if (!bCoordInRange)
	{
		return;
	}
	// ここで初めて平坦化する
}
```

軸ごとに検査してから平坦化するのが要点です。`GridIndex()` は3座標を1つの数に畳むので、**範囲外の軸でも有効なインデックスに着地します**。2x2x2 の格子で `(2, 0, 0)` はインデックス 2、つまり `(0, 1, 0)` です。`IsValidIndex()` だけ見ると通ってしまい、隣のセルを黙って壊します。

読み出しは三重線形補間で、範囲外はクランプ（端の値の平坦な外挿）です。

```cpp
const float Raw = FMath::IsNearlyZero(Cell) ? 0.0f : (Offset / Cell);
GridCoords[Axis] = FMath::Clamp(Raw, 0.0f, static_cast<float>(Dims[Axis] - 1));
```

セルサイズ 0 は1点だけのボリュームという正当な設定なので、割り算をスキップします。そうしないと非有限の座標が出てそのまま配列を引きます。

コンポーネント側の実行時コストはこれだけです。

```cpp
// Source/OcclusionCheck/Components/BakedOcclusionCheckComponent.cpp
RawOcclusion = 1.0f - BakeDataAsset->SampleOpenFraction(GetComponentLocation());
```

### 方式3: Lightmass プローブ

ライティングビルドが既に焼いている値を読みます。Lightmass はプローブごとに **sky bent normal**（ベクトルの*長さ*が空の見えている割合）と **directional light shadowing** を持っているので、そのまま遮蔽の指標として使えます。

焼き先のコンテナは World Settings の Volume Lighting Method で2通りあるので、インターフェースで抽象化します。

```cpp
// Source/OcclusionCheck/Probe/OcclusionProbeSource.h
class OCCLUSIONCHECK_API IOcclusionProbeSource
{
public:
	virtual ~IOcclusionProbeSource() = default;
	virtual EOcclusionProbeSourceType GetSourceType() const = 0;
	virtual bool Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const = 0;
};
```

```cpp
// Source/OcclusionCheck/Probe/OcclusionProbeSample.h
struct OCCLUSIONCHECK_API FOcclusionProbeSample
{
	float SkyVisibility = 1.0f;
	float DirectionalLightShadowing = 1.0f;
	bool bHasSkyVisibility = false;
	bool bValid = false;
};
```

既定値が「全開放」側なのは、モジュール全体の「未サンプル＝開放」の規約に合わせるためです。

**Auto のフォールバック**

```cpp
// Source/OcclusionCheck/Probe/OcclusionProbeSampler.cpp
auto TrySource = [&](const IOcclusionProbeSource& Source) -> bool
{
	FOcclusionProbeSample Candidate;
	if (!Source.Sample(World, WorldLocation, Candidate))
	{
		return false;
	}

	OutSample = Candidate;
	NewResolvedSourceType = Source.GetSourceType();
	return true;
};
```

**成功したときだけコミットします**。Auto は1つ目が失敗したあと同じ `OutSample` を2つ目に渡すので、直接書き込むと「失敗したソースが途中まで書いた内容」に結果が依存します。インターフェースは実装にそこまで要求していないので、呼ぶ側で守ります。

**バッファ長の検証**

volumetric lightmap を読む側は、エンジンの CPU パスをなぞります。ただし `SampleIndirectionTexture()` も `FilteredVolumeLookup()` も範囲検査を一切しないので、手前で必ず長さを検算します。

```cpp
// Source/OcclusionCheck/Probe/VoxelLayerExtent.cpp
int64 ComputeVoxelCount(const FIntVector& Dimensions)
{
	return static_cast<int64>(Dimensions.X) * Dimensions.Y * Dimensions.Z;
}

bool HasFullVoxelData(int32 LayerDataNum, const FIntVector& Dimensions, int32 BytesPerVoxel)
{
	const int64 VoxelCount = ComputeVoxelCount(Dimensions);
	return VoxelCount > 0 && LayerDataNum == VoxelCount * BytesPerVoxel;
}
```

`>=` ではなく `==` なのが効きます。各レイヤは GPU へアップロードされた時点で個別に破棄されるので、「たまたま大きい、別のレイヤ用のバッファ」を通してはいけません。ここを `>=` に緩めても、普通のレベルでは最後まで正しく動きます。

**bent normal のデコード**

ここが一番ハマりました。

```cpp
// Source/OcclusionCheck/Probe/VolumetricLightmapProbeSource.cpp
const FLinearColor Packed = FilteredVolumeLookup<FColor>(BrickTextureCoordinate, Data->BrickDataDimensions,
	(const FColor*)Data->BrickData.SkyBentNormal.Data.GetData());

const FVector BentNormal(Packed.R * 2.0f - 1.0f, Packed.G * 2.0f - 1.0f, Packed.B * 2.0f - 1.0f);

OutSample.SkyVisibility = FMath::Clamp(static_cast<float>(BentNormal.Size()), 0.0f, 1.0f);
```

(R,G,B) は符号付きベクトルを 0.5 バイアスで [0,1] に詰めたものです。シェーダ側の `GetVolumetricLightmapSkyBentNormal()`（`VolumetricLightmapShared.ush`）が `xyz * 2 - 1` で戻していて、疎サンプルを書く側の `FVolumeLightingSample::SetPackedSkyBentNormal()` も同じバイアスで詰めています。

ところが **`LightMapRendering.cpp` の CPU パスはこの `*2-1` をやっていません**。最初そちらに合わせて書いたら、屋外の sky visibility が 1 を超えてベント法線の向きも狂いました。シェーダ側に合わせるのが正解です。

エンジンは X と Z を入れ替えていますが、こちらは長さしか使わないので入れ替えは省いています。

**「読めた」と「値がある」を区別する**

```cpp
bool bReadAnyLayer = false;
// SkyBentNormal が読めたら true
// DirectionalLightShadowing が読めたら true

if (!bReadAnyLayer)
{
	return false;
}

OutSample.bValid = true;
```

どちらのレイヤも読めなかったときに `true` を返すと、両方の値が既定の「全開放」のままなのに呼び出し側は実データだと思い込みます。警告も出ず、Auto のフォールバックも止まり、アクタが永久に屋外判定のままになります。

**指標の選択**

```cpp
// Source/OcclusionCheck/Components/ProbeOcclusionCheckComponent.cpp
const float SkyOcclusion = Sample.bHasSkyVisibility ? (1.0f - Sample.SkyVisibility) : 0.0f;
const float DirectionalOcclusion = 1.0f - Sample.DirectionalLightShadowing;

switch (OcclusionMetric)
{
case EProbeOcclusionMetric::SkyVisibility:
	return SkyOcclusion;
case EProbeOcclusionMetric::DirectionalLightShadowing:
	return DirectionalOcclusion;
case EProbeOcclusionMetric::MaxOcclusion:
default:
	return FMath::Max(SkyOcclusion, DirectionalOcclusion);
}
```

sky bent normal レイヤは**ステーショナリーな Sky Light がレベルにあるときしか生成されません**。無い場合は `bHasSkyVisibility` が false のままなので、`SkyVisibility` 指標を選んでいたら一度だけ警告を出して開放扱いにします。

**この方式が動かない環境**

2つあります。どちらも無警告で「常に全開放」になるので、知らないと原因不明になります。

- **`r.AllowStaticLighting=0`** — ベイク済みプローブが存在しません。このプロジェクトはこれなので、既定ではこの方式だけ何もしません。警告文でもそう言い切るようにしました（存在しないライティングビルドを直しに行かせないため）
- **レンダラレスの専用サーバー / `-nullrhi`** — 疎サンプル経路は `FPrecomputedLightVolume::IsAddedToScene()` を要求しますが、`AddToScene()` の呼び出し元はエンジン全体で `ULevel::InitializeRenderingResources()` の1箇所だけで、その関数は `FApp::CanEverRender()` で囲われています。`CanEverRender()` は `UE_SERVER` / `IsRunningDedicatedServer()` / `-nullrhi` のいずれでも false です

後者のせいで、**ヘッドレスの自動テスト環境でもこの方式は常に開放を返します**。そのためこの方式にはテストを書いていません。

### 方式4: スフィアトレース

物理ラインレイを球状に飛ばして、ぶつかった割合を使います。レンダラにもライティングビルドにも触れないので、**オフラインを含めどの段階でも GPU が要らない**唯一の方式です。

**方向を生成する**

緯度経度グリッドだと極に密集して真上と真下を過大評価するので、フィボナッチ（黄金角）球にします。

```cpp
// Source/OcclusionCheck/Trace/SphereTraceDirections.cpp
const double GoldenAngle = UE_DOUBLE_PI * (3.0 - FMath::Sqrt(5.0));

for (int32 Index = 0; Index < NumDirections; ++Index)
{
	const double Z = 1.0 - 2.0 * (Index + 0.5) / NumDirections;
	const double RingRadius = FMath::Sqrt(FMath::Max(0.0, 1.0 - Z * Z));
	const double Azimuth = GoldenAngle * Index;

	OutDirections.Emplace(RingRadius * FMath::Cos(Azimuth), RingRadius * FMath::Sin(Azimuth), Z);
}
```

`+0.5` で各帯の中央に寄せると、最初と最後が極ちょうどに乗らず、赤道について対称になります。黄金角は double で1回だけ計算します。方位角は `NumDirections` 回積み上がるので、float の誤差だと最後の方で目に見えてずれます。

`Max(0.0, ...)` は、丸めで `Z` が [-1, 1] をわずかに外れたときの平方根を守っています。

**同期パス**

```cpp
// Source/OcclusionCheck/Trace/TraceOcclusionSampler.cpp
int32 BlockedCount = 0;
for (const FVector& Direction : Directions)
{
	if (World.LineTraceTestByChannel(Origin, Origin + Direction * TraceDistance, TraceChannel, Params))
	{
		++BlockedCount;
	}
}

return ComputeBlockedFraction(BlockedCount, Directions.Num());
```

`TraceDistance` は方式1の `SkyDistance` に相当します。ただしこちらは**「どこまで見るか」と「どこからが空か」が同一**です。レイキャストにはバウンズによる保守的な足切り段階が無く、サンプルごとに厳密に判定されるので、距離パラメータが1つで足ります。

**非同期バッチ**

`AsyncLineTraceByChannel` を使う経路では、完了判定に1つ罠があります。

```cpp
// Source/OcclusionCheck/Trace/TraceBatchCounters.cpp
void FTraceBatchCounters::SetIssuedCount(int32 InIssuedCount)
{
	IssuedCount = InIssuedCount;

	if (IssuedCount <= 0)
	{
		// 1本も積めなかったのでコールバックは永久に来ない。即座に完了扱いにする
		bComplete = true;
		return;
	}

	// 発行中に返ってきた完了を取りこぼさないため、ここでも判定する
	UpdateCompletion();
}

void FTraceBatchCounters::UpdateCompletion()
{
	if (IssuedCount > 0 && CompletedCount >= IssuedCount)
	{
		bComplete = true;
	}
}
```

完了数を比べる相手は「要求した本数」ではなく「**実際に発行できた本数**」です。`AsyncLineTraceByChannel` はハンドルを返さないことがあり、その分のコールバックは来ません。要求数で先に埋めると完了数が届かず、`IsBatchInFlight()` が永久に true のまま固まって、コンポーネントは最後の値で凍ります。ログも出ません。

厄介なのは、**全部発行できる通常時は正しく動き続ける**ことです。この分岐を削ってビルドすると普通に成功します。

バッチの寿命はこう守っています。

```cpp
CurrentBatch = MakeShared<FTraceBatch>();
const FTraceDelegate Delegate = FTraceDelegate::CreateSP(CurrentBatch.ToSharedRef(), &FTraceBatch::OnTraceCompleted);
```

`CreateSP()` は弱参照しか持たないので、飛行中にコンポーネントが破棄されてもコールバックが解放済みメモリを叩かず、単に呼ばれないだけになります。おかげでサンプラーをコンポーネントの素の値メンバとして持てます。

## 4方式の比較

| | 方式1 キャプチャ | 方式2 ベイク | 方式3 プローブ | 方式4 トレース |
|---|---|---|---|---|
| 何が遮蔽になるか | 描画されるもの全部 | 同左（ベイク時点） | ライティングビルドの結果 | **コリジョンのあるものだけ** |
| 方向解像度 | 6 x 16 x 16 = 1536 | 同左 | プローブの粒度 | 既定 64 |
| 実行時コスト | GPU: 6面レンダリング | 配列引き＋補間 | CPU バッファ読み | CPU: レイ 64本 |
| 動的な変化への追従 | **する** | しない | しない | **する** |
| 事前作業 | 不要 | エディタでベイク | ライティングビルド | **不要** |
| 専用サーバー | ✗ | **○** | ✗ | **○** |

方式1と方式4が同じ場所で違う値を出すのは設計どおりです。コリジョンの無い装飾メッシュ・フォリッジ・パーティクル・半透明はトレースが素通りし、逆に見えないブロッキングボリュームはトレースだけが完全遮蔽と判定します。

## おまけ: far クリップと開空しきい値のずれ

方式1の `SkyDistance` は2箇所に流れます。

```cpp
Capture->MaxViewDistanceOverride = SkyDistance;   // キャプチャ側
const bool bOpen = DepthTexels[TexelIndex] >= SkyDistance;   // 判定側
```

当初これを「遠クリップと開空しきい値」と理解していて、`AOcclusionBakeVolume` 側で `SkyDistance` を編集してもリグに反映されないバグを直したときも、症状を「どのテクセルもしきい値に届かず常時 ENCLOSED になる」と説明していました。**これは誤りでした。**

UE 5.8 のエンジンソースを読むと、`MaxViewDistanceOverride` が投影行列の遠平面になるのは `bFiniteFarPlane` も立てたときだけです。

```cpp
// Engine/Source/Runtime/Renderer/Private/SceneCaptureRendering.cpp
const float FarClip = CaptureComponent->MaxViewDistanceOverride > 0.0f && CaptureComponent->bFiniteFarPlane ?
	FMath::Max(CaptureComponent->MaxViewDistanceOverride, NearClip) : NearClip;
```

`bFiniteFarPlane` を設定していないので、実際に効いているのは `FSceneView::SetupViewFrustum()` の**視錐台カリングだけ**です。投影行列は既定の reversed-Z 無限遠のままなので、何も描かれなかったテクセルの深度は `Near / DeviceZ` の `DeviceZ = 0`、つまり無限大になります。しきい値をいくら上げても無限大は上回るので、「常時 ENCLOSED」にはなりません。

では何のためにしきい値があるのかというと、**カリングがバウンズ単位で保守的だから**です。切り詰めた錐台をまたぐプリミティブは「交差している」ので丸ごと描かれます。手前から遠くまで伸びる大きな1枚の床メッシュがあると、遠方のテクセルは深度 100000 を持って描画されます。しきい値が無ければこれを遮蔽と数えてしまい、屋外の地平線方向が囲まれている扱いになります。

つまり役割はこう分かれています。

- **カリング距離 = 性能**（どうせ空と判定される物を描かない）
- **しきい値 = 正しさ**（テクセル単位の最終判定）

そして必要な関係は「等しい」ではなく **カリング距離 ≥ しきい値** です。カリングがしきい値を下回ると、その間のジオメトリがカリングされて無限大になり、しきい値なら遮蔽と言うはずだったものが偽の開放になります。等しくするのは無駄も誤りも無い選び方、というだけです。

`bFiniteFarPlane = true` にするとクリップがピクセル単位になり、「描かれていない ⟺ しきい値より遠い」が構造的に等価になります。そうすればしきい値は不要になって、方式4と同じくノブが1つで済みます。挙動変更なのでまだ入れていません。

## 参考資料

- [Unreal Engine ソース `SceneCaptureRendering.cpp` / `SceneView.cpp` / `PrecomputedLightVolume.cpp`](https://github.com/EpicGames/UnrealEngine) — `MaxViewDistanceOverride` と `bFiniteFarPlane` の関係、`FApp::CanEverRender()` の条件、`AddToScene()` の呼び出し元はすべてここで確認しました（要 GitHub アカウント連携）
- `Engine/Shaders/Private/VolumetricLightmapShared.ush` の `GetVolumetricLightmapSkyBentNormal()` — bent normal の `xyz * 2 - 1` デコード
- `Engine/Source/Runtime/Renderer/Private/LightMapRendering.cpp` の `InterpolateVolumetricLightmap()` — CPU 側の読み出し手順。ただしバイアス戻しはこちらに合わせないこと

## 余談

4方式のうち3つを書き終えた時点では「同じ問いに違う角度から答えているだけ」と思っていたのですが、実際に並べてみると*測っている対象そのものが違う*ことがはっきりしました。深度キャプチャは「見えるか」、トレースは「通れるか」を測っていて、これは屋内判定という用途では別物です。半透明の壁に囲まれた場所をどちらとみなすかは、ゲームの都合で決める話でした。

一番時間を使ったのは実装ではなく、`SkyDistance` の二重の役割を自分が誤解していたことに気づく過程です。自分で書いたコメントとドキュメントが、もっともらしい間違った説明のまま何ヶ月も残っていました。エンジンのソースを1行ずつ辿るまで疑いもしなかったので、「名前から挙動を推測しない」を改めて刻みました。
