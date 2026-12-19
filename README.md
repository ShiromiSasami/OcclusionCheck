# OcclusionCheck

Unreal Engine で遮蔽率 (周囲がどれだけ遮られているか) を取得する方法を試すためのテストプロジェクトです。
アクターが「屋内（囲まれている）」か「屋外（開けている）」かを実行時に判定します。
同じ問いに対して **4 つの独立した方式**を実装し、どれも同じ公開インターフェース
（`OcclusionRatio` / `bIsEnclosed` / `OnEnclosureStateChanged`）に落とし込んでいます。

| 方式 | コンポーネント | 測っているもの | GPU | 専用サーバ |
|---|---|---|---|---|
| ① シーン深度キャプチャ | `URuntimeOcclusionCheckComponent` | 周囲 6 方向の深度が `SkyDistance` を超えたテクセルの比率 | 毎回 6 レンダー | × |
| ② 自前ベイクグリッド | `UBakedOcclusionCheckComponent` | エディタで焼いた 3D 開放率グリッドのトリリニア補間 | ベイク時のみ | ○ |
| ③ Lightmass プローブ | `UProbeOcclusionCheckComponent` | ライティングビルドが残したスカイベントノーマル長 / 影項 | なし | × |
| ④ スフィアトレース | `UTraceOcclusionCheckComponent` | 球状に飛ばしたライントレースのうち遮蔽された割合 | なし | ○ |

4 方式は「何を遮蔽と呼ぶか」が違うので、**結果は意図的に一致しません**。
① は描画されるものすべて、④ はコリジョンを持つものだけ、③ はライティングビルド時点の静的ジオメトリだけを見ます。

---

## 目次

- [環境とビルド設定](#環境とビルド設定)
- [ディレクトリ構成](#ディレクトリ構成)
- [全体アーキテクチャ](#全体アーキテクチャ)
- [共通基盤](#共通基盤)
- [方式1: シーン深度キャプチャ](#方式1-シーン深度キャプチャ)
- [方式2: 自前ベイクグリッド](#方式2-自前ベイクグリッド)
- [方式3: Lightmass プローブ](#方式3-lightmass-プローブ)
- [方式4: スフィアトレース](#方式4-スフィアトレース)
- [テスト](#テスト)
- [ログ](#ログ)
- [コメント規約](#コメント規約)
- [旧クラスからの移行](#旧クラスからの移行)

---

## 環境とビルド設定

| 項目 | 値 | 取得元 |
|---|---|---|
| エンジン | Unreal Engine 5.8 | `OcclusionCheck.uproject` の `EngineAssociation` |
| 言語規格 | C++20 | `Intermediate/Build/.../*.rsp` の `/std:c++20` |
| コンパイラ | MSVC 14.50.35737 | ビルドログ |
| グラフィックス API | DX12 / SM6 | `Config/DefaultEngine.ini` の `DefaultGraphicsRHI` と `D3D12TargetedShaderFormats` |
| 静的ライティング | **無効** (`r.AllowStaticLighting=False`) | `Config/DefaultEngine.ini` |

両ターゲットは `DefaultBuildSettings = BuildSettingsVersion.V7` / `IncludeOrderVersion = Unreal5_8` でビルドします。
UE の現行既定なので、`#if` 内の未定義識別子・戻り値の欠落・ダングリング参照・到達不能コードは
黙って通らずエラーになります。

`r.AllowStaticLighting=False` は方式3 に直接効きます。詳細は[方式3の前提条件](#前提条件と制約)。

### include パス

ファイル同士はモジュールルート相対で include します。

```cpp
#include "CubeDepth/CubeFaceAggregator.h"
```

そのため `OcclusionCheck.Build.cs` は `PublicIncludePaths.Add(ModuleDirectory)` を追加しています。
これが無いとモジュールルートは include パスに一切入りません。フラット構成の時代は
「include する側のディレクトリ」経由でだけ解決できていましたが、`BuildSettingsVersion.V7` は
旧来の再帰的 public include パスも落とすため、明示追加が必要です。

依存モジュールは `Core` / `CoreUObject` / `Engine` / `RHI` / `RenderCore` の 5 つだけです。
**`UnrealEd` に依存していません**。方式2 のベイクがエディタ専用でありながら進捗ダイアログを出さず
`LogOcclusionBake` へのログだけなのは、この制約の結果です。

---

## ディレクトリ構成

```
Source/OcclusionCheck/
├── OcclusionCheck.h/.cpp, OcclusionCheck.Build.cs  # モジュールのエントリポイントとビルド設定
├── Shared/       # 4方式が共有する平滑化・状態更新・デリゲート
├── CubeDepth/    # シーン深度キューブマップのキャプチャと集計（方式1・方式2が共有）
├── Trace/        # スフィアライントレースによる遮蔽サンプリング（方式4）
├── Probe/        # Lightmass ベイク済みプローブの読み取り（方式3）
├── Bake/         # 自前ベイクのデータアセット・ボリューム・グリッド算術（方式2）
├── Components/   # 4方式を実行時に露出するアクターコンポーネントと共通基底
└── Tests/        # 上記の純粋ロジックに対する自動テスト（9件）
```

`CubeDepth/` が方式1 と方式2 の両方から使われている点が構成上の要です。
方式2 のベイクは「方式1 を 1 グリッド点ずつオフラインで走らせる」ものなので、
キャプチャリグの構築・同期読み戻し・6 面集計をそのまま共有しています。

---

## 全体アーキテクチャ

```mermaid
graph TD
    Base["UOcclusionCheckComponentBase<br/>UCLASS(Abstract)"]

    Base --> M1["方式1<br/>URuntimeOcclusionCheckComponent"]
    Base --> M2["方式2<br/>UBakedOcclusionCheckComponent"]
    Base --> M3["方式3<br/>UProbeOcclusionCheckComponent"]
    Base --> M4["方式4<br/>UTraceOcclusionCheckComponent"]

    M1 --> CD["CubeDepth/<br/>キャプチャリグ・読み戻し・6面集計"]
    M2 --> BD["Bake/OcclusionBakeData<br/>3D開放率グリッド"]
    M3 --> PS["Probe/<br/>プローブソース2種と解決役"]
    M4 --> TS["Trace/<br/>方向生成・同期/非同期トレース"]

    BV["Bake/AOcclusionBakeVolume<br/>エディタ専用ベイク"] --> CD
    BV -->|"ベイク結果を書き込む"| BD

    Base --> SU["Shared/FOcclusionStateUpdate<br/>平滑化・ログ・デリゲート・画面表示"]
    SU --> SM["Shared/FOcclusionSmoothing<br/>FInterpTo + ヒステリシス"]
```

方式ごとに違うのは **「生の遮蔽値 `RawOcclusion` をどう作るか」だけ** です。
そこから先（平滑化・ヒステリシス・ログ・デリゲート・画面表示）は 1 箇所に集約されています。

---

## 共通基盤

### `UOcclusionCheckComponentBase`

`Components/OcclusionCheckComponentBase.h/.cpp`。`UCLASS(Abstract)` な `USceneComponent` で、
4 方式が共有するものをここで **1 度だけ**宣言します。

**共有プロパティ（7 個）**

| プロパティ | 既定値 | 制約 | 意味 |
|---|---|---|---|
| `SampleInterval` | 0.2 | `ClampMin=0.01` | サンプリングと平滑化の周期（秒） |
| `SmoothingSpeed` | 3.0 | `ClampMin=0.0` | `FInterpTo` の補間速度。0 で即時反映 |
| `EnclosedThreshold` | 0.7 | `[0, 1]` | ここ以上で「閉」に遷移（ヒステリシス上限） |
| `OpenThreshold` | 0.3 | `[0, 1]` | ここ以下で「開」に戻す（ヒステリシス下限） |
| `bShowDebug` | false | — | 画面表示と方式固有のデバッグ描画を有効化 |
| `OcclusionRatio` | 0.0 | `BlueprintReadOnly` | 平滑化済み遮蔽率。0=完全開放、1=完全遮蔽 |
| `bIsEnclosed` | false | `BlueprintReadOnly` | ヒステリシス判定結果 |

`OnEnclosureStateChanged`（`BlueprintAssignable`）もここで 1 度だけ宣言します。

**派生が実装する 3 つの仮想関数**

```cpp
/** 方式ごとの生の遮蔽値(0=開放, 1=遮蔽)を返す。 */
virtual float SampleRawOcclusion() PURE_VIRTUAL(...);

/** 画面デバッグ表示の末尾に足す方式固有の文字列。 */
virtual FString GetDebugDetail() const { return FString(); }

/** bShowDebug時の方式固有のデバッグ描画。 */
virtual void DrawMethodDebug() const {}
```

`SampleRawOcclusion()` だけが必須です。`GetDebugDetail()` は方式3（解決したソース名）と
方式4（トレース本数）が、`DrawMethodDebug()` は方式3 と方式4 が override します。

**`BeginPlay` / `EndPlay` は基底で override していません。**
各派生が自分の準備を終えてから `StartSampling()` を呼び、`EndPlay` で `StopSampling()` を呼びます。
方式1 はキャプチャリグの構築とブラックリスト適用の順序が意味を持つので、
基底が `BeginPlay` を握ると元の順序を崩すことになります。

### サンプリングのフロー

```mermaid
sequenceDiagram
    participant D as 派生コンポーネント
    participant B as 基底 (Base)
    participant T as TimerManager
    participant SU as FOcclusionStateUpdate
    participant SM as FOcclusionSmoothing

    D->>B: StartSampling()
    B->>B: UpdateSmoothing() を即時1回
    B->>T: SetTimer(SampleInterval, ループ)

    loop SampleInterval 毎
        T->>B: UpdateSmoothing()
        B->>D: SampleRawOcclusion()
        D-->>B: RawOcclusion
        B->>D: GetDebugDetail()
        B->>SU: Apply(...)
        SU->>SM: UpdateRatioAndEnclosure(...)
        SM-->>SU: 状態が変わったか
        SU->>SU: Verbose ログ
        alt 状態が変わった
            SU->>SU: Log ログ
            SU->>D: OnEnclosureStateChanged.Broadcast()
        end
        alt bShowDebug
            SU->>SU: AddOnScreenDebugMessage
            B->>D: DrawMethodDebug()
        end
    end
```

`StartSampling()` が**タイマー登録の前に 1 回 `UpdateSmoothing()` を呼ぶ**ので、
`BeginPlay` 直後から `OcclusionRatio` が 0 のまま `SampleInterval` 秒放置されることはありません。

### `FOcclusionSmoothing`

`Shared/OcclusionSmoothing.h/.cpp`。平滑化とヒステリシスの本体です。

```cpp
InOutOcclusionRatio = FMath::FInterpTo(InOutOcclusionRatio, RawOcclusion, SampleInterval, SmoothingSpeed);

const float UpperEdge = FMath::Max(EnclosedThreshold, OpenThreshold);
const float LowerEdge = FMath::Min(EnclosedThreshold, OpenThreshold);

const bool bNewEnclosed = (InOutOcclusionRatio >= UpperEdge) ? true
                        : (InOutOcclusionRatio <= LowerEdge ? false : InOutIsEnclosed);
```

`Max` / `Min` で上下端を取り直しているので、`EnclosedThreshold < OpenThreshold` と
**逆に設定されてもヒステリシスとして機能します**（単一閾値になってバタつくことはない）。
2 つの閾値の間にいる間は前の状態を保持し、状態が変わった呼び出しだけ `true` を返します。

### `FOcclusionStateUpdate`

`Shared/OcclusionStateUpdate.h/.cpp`。平滑化のあとに続く 4 つの処理を 1 つにまとめたものです。
処理順は固定で、平滑化 → Verbose ログ → 変化ログ → `Broadcast` → 画面表示。

画面表示のキーには `reinterpret_cast<uint64>(&Owner)` を使っています。
1 アクターに 4 方式を同時に付けても、それぞれが自分の行を持ちます。

### `FOnEnclosureStateChanged`

`Shared/EnclosureStateChanged.h`。`bIsEnclosed` が反転した時だけ発火する
`DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam` です。
計算ロジックである `FOcclusionSmoothing` とは別のヘッダに置いています。
Blueprint がバインドする公開契約なので、算術の名前が付いたファイルの中を探させたくないためです。

---

## 方式1: シーン深度キャプチャ

`Components/RuntimeOcclusionCheckComponent.h/.cpp`。

周囲 6 方向に低解像度のシーン深度をキャプチャし、深度が `SkyDistance` 以上のテクセルを
「空が見えている」と数えて開放率を出します。`RawOcclusion = 1 - OpenFraction`。

### キャプチャリグを組む

`FCubeFaceCaptureRig`（`CubeDepth/CubeFaceCaptureRig.h/.cpp`）が担当します。
方式1 と方式2 の両方から呼ばれる静的ヘルパ群です。

**面番号と向き**（`ECubeFace` の順）

| 面番号 | 方向 | forward | up |
|---|---|---|---|
| 0 | +X | `(1, 0, 0)` | `(0, 1, 0)` |
| 1 | -X | `(-1, 0, 0)` | `(0, 1, 0)` |
| 2 | +Y | `(0, 1, 0)` | `(0, 0, -1)` |
| 3 | -Y | `(0, -1, 0)` | `(0, 0, 1)` |
| 4 | +Z | `(0, 0, 1)` | `(0, 1, 0)` |
| 5 | -Z | `(0, 0, -1)` | `(0, 1, 0)` |

回転は `FRotationMatrix::MakeFromXZ(forward, up).Rotator()` で作ります。

**`USceneCaptureComponentCube` ではなく 6 個の `USceneCaptureComponent2D` を使う理由**:
キューブキャプチャは常に 6 面を一度に描画するので、この実装の軸である
**1 トリガー 1 面のラウンドロビン**を安く実現できません。

コンストラクタで 6 個を `CreateDefaultSubobject`（`DepthCapture_PosX` … `DepthCapture_NegZ`）し、
`BeginPlay` で `AttachAndOrientFaceCapture()` を呼びます。

```cpp
Capture->AttachToComponent(AttachParent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
Capture->SetUsingAbsoluteRotation(true);   // オーナーが回っても面の向きは世界軸に固定
Capture->SetWorldRotation(GetFaceRotation(FaceIndex));
```

`SetUsingAbsoluteRotation(true)` が重要です。オーナーが向きを変えても 6 面は世界軸に固定され、
同じ場所なら同じ開放率が出ます。

### キャプチャの設定

```cpp
Capture->CaptureSource = SCS_SceneDepth;   // 深度だけが欲しい
Capture->bCaptureEveryFrame = false;       // CaptureScene() を明示的に呼ぶ
Capture->bCaptureOnMovement = false;
Capture->MaxViewDistanceOverride = SkyDistance;
Capture->FOVAngle = 90.0f;                 // 6面で全球を覆う
```

レンダーターゲットは `PF_R32_FLOAT` の正方形（`CreateDepthRenderTarget`）です。

**`MaxViewDistanceOverride` はカリング距離であって far クリップではありません。**
カリングはプリミティブの**バウンズ**に対して判定されるので、足元から地平線まで伸びる 1 枚の
大きなメッシュは丸ごと残り、遠方のテクセルまで描画されます。
それを「開放」と呼べるのはテクセル単位の `>= SkyDistance` 比較だけです。
「何か描画されたか」で判定すると屋外の地平線が遮蔽として読まれ、
しかもその結果はレベルがジオメトリをどう分割しているかに依存してしまいます。

なお far クリップ自体は `bFiniteFarPlane` で有効化できますが、**採用していません**。
判断の根拠は `docs/articles/occlusion.md` に記載しています。

### キャプチャのトリガー

```mermaid
flowchart TD
    BP["BeginPlay"] --> ATT["6面を Attach + 向き設定"]
    ATT --> BL["ApplyCaptureBlacklist"]
    BL --> TC0["TriggerCapture(現在位置)"]
    TC0 --> SUB["TransformUpdated を購読"]
    SUB --> SS["StartSampling"]
    SS --> REG["UDebugDrawService::Register"]

    MOVE["オーナーが移動<br/>TransformUpdated"] --> PRIME{"プライミング<br/>完了?"}
    PRIME -->|"未完了"| IGN["無視"]
    PRIME -->|"完了"| DIST{"前回位置から<br/>MinCaptureMoveDistance<br/>以上動いた?"}
    DIST -->|"いいえ"| IGN
    DIST -->|"はい"| TC["TriggerCapture"]

    TC --> RIG["EnsureCaptureRig<br/>SkyDistance/解像度の差分を反映"]
    RIG --> ONE["1面 CaptureScene<br/>→ キューへ1件<br/>次面へ進める"]
    ONE --> PUMP["PumpReadback<br/>消費1件 + 要求1件"]
    TICK["TickComponent<br/>やることがある間だけ"] --> PUMP
```

キャプチャとリードバックはここで分かれています。`EnqueueCapture()` が
`CaptureScene()` を撮ってキューへ積むところまでを担い、`PumpReadback()` が
そのキューを捌きます。`TriggerCapture()` は 2 つを続けて呼ぶだけです。

サンプリングタイマーは**平滑化だけ**を回します。キャプチャを起こすのはオーナーの移動です
（`SampleRawOcclusion()` は保持している `RawOcclusion` を返すだけ）。

**ティックはエッジ駆動です。** `PumpReadback()` の末尾が
「要求が実行中」「結果が未消費」「キューに残りがある」のいずれかで
`SetComponentTickEnabled(true)`、すべて無ければ `false` を呼びます。
コンストラクタが `bStartWithTickEnabled = false` で始まるので、
**やることが無い間は 1 フレームも回りません**。両モードとも、1 トリガー分を
捌く数フレームだけ有効になります。移動しない間に毎フレーム空振りすることはありません。

ポーリング自体は残ります。`FRHIGPUFence` に完了コールバックが無く、`Poll()` の
ドキュメントが「false なら他の仕事をして次フレームに聞き直せ」と指示しているためです。
減らせるのは「何もしていないときのティック」だけです。

**プライミング**: `BeginPlay` の直後は 6 面のうち 1 面しか撮れていないので、
残り 5 面は「未サンプル = 開放」のシード値です。`bInitialPrimeComplete` が立つまで
移動トリガーを無視し、ラウンドロビン中は `ConsumeSample()` が次の面を
`EnqueueCapture()` で積み足して 6 面揃うまで自走します。
**積むだけで排出はしない**ので、外側の `PumpReadback()` のループがそのまま次の面を拾います
（`TriggerCapture()` を呼び戻すと最大 6 段の再帰になります）。

### 唯一のトグル

- **`bUseAsyncReadback`**（既定 `true`）— `true`: GPU→CPU の読み戻しを非ブロッキングにします。
  `false`: ゲームスレッドを止めて読みます（`ReadLinearColorPixels()` が内部で
  `FlushRenderingCommands()` を呼ぶため）。

**粒度は両モードで同じです。** キャプチャは 1 トリガーに 1 面のラウンドロビン、
読み戻しは 1 フレームに 1 面。`bUseAsyncReadback` が決めるのは
**ゲームスレッドを止めるかどうかだけ**で、面の分割には影響しません。
したがって 1 フレームあたりのシーン描画は 1 回、`FlushRenderingCommands()` も最大 1 回です。

その代わり、1 つの集計サンプルを構成する 6 面は最大 6 × `MinCaptureMoveDistance` 分ずれます。
そのずれは `SmoothingSpeed` で吸収されます。

このトグルは読み戻しを要求する毎に読むので、実行中に切り替えると次の要求から効きます。
ただし 1 つだけ意図的な例外があります。
**読み戻しが実行中に `bUseAsyncReadback` を off にしても、その 1 件は非同期経路のまま完走させます。**
非同期の縮約コマンドは共有の面集計をレンダースレッドから書き、
ブロッキング経路は同じ集計をゲームスレッドから書くためです。
完走した次の面から同期に切り替わります。

この規則は `GetActiveReadback()` の 1 行に閉じています。

```cpp
const bool bAsyncPath = bUseAsyncReadback || AsyncReadback.IsRequestInFlight();
```

**`bUseAsyncReadback` を読むのはここだけです。**

`SkyDistance`、`CubemapResolution`、ブラックリスト系も `BeginPlay` 時ではなく
トリガー毎に再適用します。ただし `CubemapResolution` の変更は
**実行中の読み戻しが抜けるまで保留**します（`if (!AsyncReadback.IsRequestInFlight())`）。
レンダーターゲットを下から差し替えると、キューに入ったレンダーコマンドが
解放済みリソースを指すことになるためです。
判定に `bUseAsyncReadback` は入りません。実行中の要求は設計上つねに非同期経路にいるので、
モードではなく「実行中か」だけを見ます。

### 深度を読む — 1 つのプロトコル、2 つの実装

読み戻しには同期と非同期の 2 経路がありますが、**呼び出し側から見た形は 1 つ**です。
`ICubeDepthReadback`（`CubeDepth/CubeDepthReadback.h`）が両者の共通プロトコルです。

```cpp
virtual void RequestFace(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget,
    float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator) = 0;
virtual bool IsRequestInFlight() const = 0;   // 同期実装は常に false
virtual void Poll() = 0;                      // 同期実装は何もしない
virtual bool HasResult() const = 0;
virtual FCubeOcclusionSample TakeResult() = 0;
```

2 経路の違いは型ではなく**タイミング**だけです
（`FCubeOcclusionSample` は元から両者の共通の結果型でした）。
同期は `RequestFace()` の直後に `HasResult()` が立ち、非同期は数フレーム後に立ちます。
その差は `IsRequestInFlight()` が答えるので、コンポーネント側は 1 本のループで両方を捌けます。

```cpp
void URuntimeOcclusionCheckComponent::PumpReadback()
{
	ConsumeReadyResult();

	ICubeDepthReadback& Readback = GetActiveReadback();

	if (!Readback.IsRequestInFlight() && PendingFaceQueue.Num() > 0)
	{
		const int32 FaceIndex = PendingFaceQueue[0];
		PendingFaceQueue.RemoveAt(0);
		Readback.RequestFace(FaceIndex, FaceRenderTargets[FaceIndex],
			GetEffectiveSkyDistance(), /*bBuildMask=*/bShowDebug, Aggregator);
	}

	SetComponentTickEnabled(Readback.IsRequestInFlight() || Readback.HasResult() || PendingFaceQueue.Num() > 0);
}
```

**1 回の呼び出しで進むのは「消費 1 件 + 要求 1 件」までです。** ループを回さないので、
同期でも非同期でも 1 フレームに 1 面しか読みません。同期は `RequestFace()` の直後に
`HasResult()` が立つため、次のフレームの `TickComponent` がそれを消費して次の面を要求します。

**`GetActiveReadback()` を消費と要求で分けて解決しているのが要点です。**
消費で `bRequestInFlight` が下りた瞬間に `bUseAsyncReadback = false` が効くべきなので、
参照をキャッシュすると非同期を off にしたのに次の 1 件がまた非同期に乗ります。

**消費を要求より先に置いているのも意図的です。** プライミング中の `ConsumeSample()` は
`EnqueueCapture()` でキューに積むので、同じ呼び出しの要求ブランチがそれを拾います。
これで「消費 1 + キャプチャ 1 + 読み戻し 1」が 1 フレームに収まります。

`FCubeDepthSyncReadback::SampleFace()` は**静的関数としても残しています**。
方式2 のベイクは完全に同期で、プル型の結果を必要としない（6 面投げてから
`Aggregator.GetSample()` を読むだけ）ため、そちらは静的版を直接呼びます。

```mermaid
flowchart TD
    subgraph SYNC["同期: FCubeDepthSyncReadback::SampleFace"]
        S1["GameThread_GetRenderTargetResource"] --> S2["ReadLinearColorPixels<br/>RCM_MinMax"]
        S2 --> S3{"テクセル数が<br/>平方数?"}
        S3 -->|"いいえ"| S4["ensure して面をスキップ"]
        S3 -->|"はい"| S5["各テクセルの R 成分を抽出"]
        S5 --> S6["Aggregator.SubmitFace"]
        S6 --> S7["PendingResult に複写<br/>bHasResult = true"]
    end

    subgraph ASYNC["非同期: FCubeDepthAsyncReadback"]
        A1["RequestFace<br/>正方チェック"] --> A2["ENQUEUE_RENDER_COMMAND<br/>RequestCopy"]
        A2 --> A3["EnqueueCopy<br/>bCopyEnqueued = true"]
        A3 --> A4["Poll: IsReady() を待つ"]
        A4 --> A5["ENQUEUE_RENDER_COMMAND<br/>Reduce"]
        A5 --> A6["Lock で行ピッチ取得"]
        A6 --> A7{"ピッチ >= FaceSize?"}
        A7 -->|"いいえ"| A8["ensure して面をスキップ"]
        A7 -->|"ピッチが広い"| A9["行ごとに詰めてコピー"]
        A7 -->|"ちょうど"| A10["そのまま使う"]
        A9 --> A11["Aggregator->SubmitFace"]
        A10 --> A11
        A11 --> A12["PendingResult に複写<br/>bHasResult = true"]
    end
```

**同期経路**（`CubeDepth/CubeDepthSyncReadback.*`）は読み戻し結果からテクセル数の
平方根で面サイズを導くので、正方形であることを `ensure` してから進みます。
非正方なら末尾を超えて読むのではなく面をスキップし、集計側の「未サンプル = 開放」を残します。

**非同期経路**（`CubeDepth/CubeDepthAsyncReadback.*`）は縮約をレンダースレッドで行います。
そこでの領域外読み取りは追跡が困難なので、同じ「正方形」不変条件を両端で守ります。

- `RequestFace()` はレンダーターゲットが正方形であることを `ensure`
- 縮約側は**ステージングの行ピッチが面サイズ以上**であることを `ensure`
  （ピッチは GPU アラインメントで**広がる**ことはあっても狭くはならない）
- ピッチが面サイズより広い場合は行ごとに詰めてコピーしてから縮約

状態機械は次の 4 変数で進みます。

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Requested: RequestFace で bRequestInFlight = true
    Requested --> Copied: レンダースレッドで bCopyEnqueued = true
    Requested --> Idle: bCopyEnqueueFailed を Poll がリセット
    Copied --> Reducing: Poll が IsReady 確認 / bReduceDispatched = true
    Reducing --> HasResult: 縮約完了 / bHasResult = true
    HasResult --> Idle: TakeResult
```

`bCopyEnqueueFailed` は、レンダースレッドがソーステクスチャを取れなかった場合に
`Poll()` がリクエストを畳んで抜けるための経路です。これが無いと
フェンスが永久に未通知のまま `IsRequestInFlight()` が下りません。

`EndPlay` では読み戻しが実行中なら `FlushRenderingCommands()` を呼んで、
レンダースレッドが破棄済みの集計を触るのを防ぎます。

### 6 面を集計する

`FCubeFaceAggregator`（`CubeDepth/CubeFaceAggregator.h/.cpp`）が集計の**唯一の入口**です。
両読み戻し経路から 1 面ずつ流し込まれます。

```mermaid
flowchart TD
    IN["SubmitFace(texels, FaceSize, FaceIndex, SkyDistance, bBuildMask)"]
    IN --> V1{"FaceIndex が<br/>[0, 6)?"}
    V1 -->|"いいえ"| REJ["何もしない"]
    V1 -->|"はい"| V2{"texels != null<br/>かつ FaceSize > 0?"}
    V2 -->|"いいえ"| REJ
    V2 -->|"はい"| EI["EnsureInitialized"]
    EI --> CO["FCubeFaceDepth::CountOpen<br/>面の向きに依存しない"]
    CO --> MK{"bBuildMask?"}
    MK -->|"はい"| WM["FCubeFaceDepth::WriteMask<br/>クロス展開図へ"]
    MK -->|"いいえ"| UP
    WM --> UP["当該面のカウントを置換"]
    UP --> SUM["6面の総和から<br/>OpenFraction を再計算"]
```

**`EnsureInitialized` が守っている 2 つの不変条件**

1. `FaceSize` が変わったら、カウントとクロスマスクを**作り直す**（前のサイズ用のバッファを再利用しない）
2. 未初期化なら 6 面すべてを `FaceSize * FaceSize` の「全開放」でシードする

2 の「未サンプル = 開放」は方式2 の `UOcclusionBakeData` にも引き継がれる規約です。

**入力検査が厳しい理由**: カウントは縮約後に**無条件で代入**されます。
`FaceSize` が 0 の面を通してしまうと、その面の「未サンプル = 開放」シードが 0/0 に置き換わり、
その面が集計から丸ごと落ちます。結果は残り 5 面の言い分に寄り、開放として読まれません。
負の `FaceSize` はさらに悪く、`FaceSize * FaceSize` が正のテクセル数に戻るので、
テクセルを持たない面のポインタを読むことになります。

### `FCubeFaceDepth` — 責務で 2 つに分かれた縮約

`CubeDepth/CubeFaceDepth.h/.cpp`。

```cpp
/** 開放/総テクセル数を加算する。面の向きには依存しない。 */
static void CountOpen(const float* DepthTexels, int32 FaceSize, float SkyDistance,
    int64& InOutOpenCount, int64& InOutTotalCount);

/** 4x3クロス展開図の該当セルへ開放/遮蔽の色を書き込む。 */
static void WriteMask(const float* DepthTexels, int32 FaceSize, int32 FaceIndex,
    float SkyDistance, FCubeOcclusionSample& InOutSample);
```

**`CountOpen` は面の向きを一切知りません。** `>= SkyDistance` を数えるだけなので、
向きのテーブルが壊れても遮蔽率は正しく出ます。向きを知っているのは `WriteMask` だけ、
つまりデバッグ画像だけです（詳細は[デバッグ表示](#デバッグ表示)）。

### `FCubeOcclusionSample`

`CubeDepth/CubeOcclusionSample.h`。結果の値型で、同時に**「正しいデバッグマスクとは何か」の
唯一の定義**です。

`MaskPixels` / `MaskWidth` / `MaskHeight` は常に一緒に動くので、構造体自身が
クロス配置の式（`MaskWidthForFaceSize` / `MaskHeightForFaceSize`）、確保とリセットの対、
そして 2 つの述語を持ちます。

| 述語 | 使う側 |
|---|---|
| `HasMaskForFaceSize()` | マスクへ**書く**前（`WriteMask`） |
| `HasConsistentMask()` | マスクから**読む**前（テクスチャ更新） |

確保する側と検証する側が同じファイルにいるので、レイアウトの式を片方だけ変えて
「検証が永久に失敗してマスクが黙って描かれない」状態になることがありません。

### ブラックリスト

`Occlusion|Blacklist` カテゴリで、各面キャプチャが走査する対象を減らせます。

- **`BlacklistActors`** — 全 6 面の `HiddenActors` に設定
- **`bHideParticles` / `bHideFoliage` / `bHideSkeletalMeshes` / `bHideTranslucency` / `bHideDecals`** —
  全 6 面の `ShowFlags` トグル

`BeginPlay` 時だけでなく**キャプチャトリガー毎に 6 面へ再適用**します
（`TriggerCapture()` から `ApplyCaptureBlacklist()`）。Blueprint や PIE 中の Details パネルからの
変更が次のキャプチャに届きます。6 回の `HiddenActors` 代入と 5 個のショーフラグ書き込みは、
同じトリガーがこれから発行するシーンキャプチャに比べれば無視できるコストです。
`AOcclusionBakeVolume` もベイクの合間に自分のコピーを同じ理由で再適用します。

### 実行時に値が壊れないようにする

数値プロパティには `ClampMin` / `ClampMax` が付いているので Details パネルは
壊れる値を弾きます。

| プロパティ | 制約 | 破ると何が起きるか |
|---|---|---|
| `CubemapResolution` | `>= 1` | 0 だと 0x0 のレンダーターゲットを作る |
| `SampleInterval` | `>= 0.01` | 0 だと `SetTimer` がタイマーを張らず `OcclusionRatio` が固まる |
| `SkyDistance` | `>= 1.0` | 0 以下だと全テクセルが開放と比較され、永久に「開放」を報告する |
| `MinCaptureMoveDistance` | `>= 1.0` | — |

ただし `ClampMin` が縛るのは Details パネルだけです。これらは全て `BlueprintReadWrite` なので、
実行時に下限を超えて書けます。そこで `CubemapResolution` と `SkyDistance` は
**使う場所でもクランプ**しています。`SkyDistance` は `GetEffectiveSkyDistance()` を必ず通します。
この値はキャプチャのカリング距離と読み戻しの開放判定閾値を**兼ねている**ので、
片方だけ丸めると両者がずれます。`AOcclusionBakeVolume` も自分の `SkyDistance` を同様に守ります。

### デバッグ表示

`bShowDebug` が立っている時だけ動く経路です。**既定は off で、off の間は一切コストを払いません。**

`bShowDebug` はキャプチャ毎に読まれ、**描画時ではなく発生源でマスクを止めます**。
クロスマスクは `FCubeFaceDepth::WriteMask` の中でテクセル毎に分岐 1 回・セル座標計算・
`FColor` 書き込みを追加し、さらに読み戻し毎にクロス画像を丸ごと 2 回コピーして
トランジェントテクスチャへアップロードします。

off に戻すとアップロードも止まります（最後の画像を永久に GPU へ押し続けたりしません）。
on に戻すと面が巡ってくるごとに 1 面ずつ埋まるので、パネルは数回のキャプチャを掛けて
完成します。一度に全部揃うわけではありません。

**1. `WriteMask` — 6 面をクロス展開図へ並べる**

4 列 × 3 行のセルに 6 面を配置します。

| | 列0 | 列1 | 列2 | 列3 |
|---|---|---|---|---|
| **行0** | | 面4 (+Z) | | |
| **行1** | 面0 (+X) | 面2 (+Y) | 面1 (-X) | 面3 (-Y) |
| **行2** | | 面5 (-Z) | | |

各面のテクセルは `FlipX` / `FlipY` → 時計回り回転 → 回転後 `FlipX` の順に変換してから
セルのオフセットを足します。テーブルは `WriteMask` の関数ローカル `static constexpr` です。

```cpp
static constexpr int32 FaceCellCol[NumCubeFaces] = { 0, 2, 1, 3, 1, 1 };
static constexpr int32 FaceCellRow[NumCubeFaces] = { 1, 1, 1, 1, 0, 2 };
static constexpr bool FaceFlipX[NumCubeFaces] = { true, true, true, true, true, true };
static constexpr bool FaceFlipY[NumCubeFaces] = { false, false, true, false, false, false };
static constexpr int32 FaceRotateCW[NumCubeFaces] = { 3, 1, 0, 0, 0, 0 };
static constexpr bool FacePostRotateFlipX[NumCubeFaces] = { true, true, false, true, false, false };
```

側面 4 面は `cell+u` が forward を Z 軸まわり +90 度（反時計）に倒した向きで、
`cell+v` が世界の下 (-Z) で揃います。導出は
`docs/articles/occlusion.md` にあります。

**このテーブルが壊れても遮蔽率は正しいままです。** キャプチャは描画され、
`CountOpen` はマスクとは独立に数えます。壊れるのはデバッグ画像だけなので、
それを見張るのがテスト `OcclusionCheck.CubeFaceDepth` の仕事です。

**2. テクスチャへ上げる** — `UpdateDebugMaskTexture()`

`HasConsistentMask()` を通してから、サイズが違えば
`UTexture2D::CreateTransient(PF_B8G8R8A8)` を作り直します（`Filter = TF_Nearest`：
1 テクセル 1 ピクセルで見たいので補間させません）。
ピクセルはヒープへコピーし、`UpdateTextureRegions` のクリーンアップラムダで解放します。

**3. 画面に描く** — `OnDebugDraw()`

`UDebugDrawService::Register(TEXT("Game"), ...)` で登録したデリゲートから
`Canvas` へ描きます。画面左上 (20, 20) に `DebugMaskDisplaySize`（既定 576x432 px）で
テクスチャを貼り、4x3 のセル境界に黒い罫線を引いて、
`Occlusion Mask (green=open, red=occluded)` のラベルを添えます。

**4. キャプチャ点を描く** — `DrawDebugCapturePoint()`

`TriggerCapture()` の先頭で、現在位置に半径 15 の黄色い球と、
6 面それぞれの回転の座標軸（長さ 50）を描きます。
`SetUsingAbsoluteRotation(true)` が効いていることを目で確認できます。

---

## 方式2: 自前ベイクグリッド

静的ジオメトリ相手なら、方式1 の毎回のシーンキャプチャを
**エディタで 1 度焼く + 実行時は安価な参照**に置き換えられます。3 つのクラスで構成します。

```mermaid
flowchart LR
    subgraph EDITOR["エディタ（1度だけ）"]
        BV["AOcclusionBakeVolume<br/>ブラシ範囲を配置"]
        BV -->|"Bake Occlusion ボタン"| SWEEP["格子点を走査<br/>各点で6面深度キャプチャ"]
        SWEEP -->|"開放率を書き込む"| DA["UOcclusionBakeData<br/>UDataAsset"]
    end

    subgraph RUNTIME["実行時（毎サンプル）"]
        C["UBakedOcclusionCheckComponent"] -->|"自分の世界座標"| DA
        DA -->|"トリリニア補間"| C
    end
```

実行時コストは `TArray<float>` のインデックス計算と補間だけです。
レンダラも GPU も触らないので、**レンダラ無しの専用サーバでも動きます**。
GPU の仕事は確かに重いのですが、それはすべてエディタのベイク時に 1 度だけ払われます。

### グリッドを決める

`Bake/OcclusionBakeGrid.h/.cpp`。ワールドもアクターもブラシも要らない純粋な算術です
（だから[テスト](#テスト)できます）。

**3 つの自由関数**

```cpp
namespace OcclusionBakeGrid
{
    FIntVector ComputeDimensions(const FVector& Extent, float Spacing);
    FVector    ComputeCellSize(const FIntVector& Dimensions, const FVector& Extent, float Spacing);
    int32      SaturatingPointCount(const FIntVector& Dimensions);
}
```

- `ComputeDimensions` — 各軸 `floor(2 * Extent / Spacing + 0.5) + 1`。
  `double` で計算して `[1, MAX_int32]` に**クランプしてからキャスト**します
  （巨大なボリュームに小さな間隔を与えても `FMath::RoundToInt` が範囲外に届きません）。
  `Spacing <= 0` は 1.0 uu 扱い。全軸が必ず 1 点以上になります。
- `ComputeCellSize` — 点が 2 つ以上ある軸は `2 * Extent / (Dimensions - 1)`。
  **割り切れるので格子がバウンズにぴったり収まります**。1 点の軸は `Max(Spacing, 1.0)`。
- `SaturatingPointCount` — 64bit で掛けて `MAX_int32` で飽和させます。

飽和が一番効いている箇所です。これが壊れてもビルドは成功し、小さなボリュームは正しく焼けます。
大きなボリュームだけが**負の点数**にラップし、50,000 点の上限をすり抜けて
終わらないベイクを始めます。

**`FOcclusionBakeGridLayout`** が上の 3 つを「配置」に合成します。

```cpp
struct FOcclusionBakeGridLayout
{
    FVector    Origin;       // = Center - Extent（バウンズの最小コーナー）
    FVector    CellSize;
    FIntVector Dimensions;

    static FOcclusionBakeGridLayout FromBounds(const FVector& Center, const FVector& Extent, float Spacing);
    int32   PointCount() const;
    FVector PointLocation(const FIntVector& Coordinate) const;
    void    ForEachPoint(TFunctionRef<void(const FIntVector&, const FVector&)> Visitor) const;
};
```

`ForEachPoint()` は **Z → Y → X の順**で各座標をちょうど 1 回訪れます。
ベイクの走査とデバッグ描画の両方がこれを使うので、順序がずれる余地がありません。

### ベイクする

`Bake/OcclusionBakeVolume.h/.cpp`。`APostProcessVolume` や `ALightmassImportanceVolume` と同じ
**マップに配置する `AVolume`** です。Place Actors パネルからレベルへ置き、
ブラシを焼きたい範囲までリサイズします。ホストアクターは要りません。

グリッド範囲は配置したブラシ自身（`AVolume::GetBounds()`、軸平行・回転は無視）から取るので、
別の extent プロパティはありません。

```mermaid
flowchart TD
    BTN["Bake Occlusion ボタン<br/>UFUNCTION(CallInEditor)"] --> PRE{"CheckBakePreconditions"}
    PRE -->|"失敗"| ERR["LogOcclusionBake に Error<br/>中断"]
    PRE -->|"成功"| LAY["FromBounds で配置を決める"]
    LAY --> BB["BakeDataAsset->BeginBake"]
    BB --> DIM{"Dimensions が<br/>要求と一致?"}
    DIM -->|"いいえ"| ERR
    DIM -->|"はい"| RIG["EnsureCaptureRig"]
    RIG --> SAVE["CaptureAnchor の相対位置を退避"]
    SAVE --> LOOP["ForEachPoint で走査"]
    LOOP --> MV["CaptureAnchor を格子点へ"]
    MV --> CAP["6面 CaptureScene<br/>+ 同期読み戻し<br/>bBuildMask = false"]
    CAP --> WS["WriteSample(座標, OpenFraction)"]
    WS --> PROG{"100点ごと"}
    PROG -->|"はい"| LOG["進捗ログ"]
    PROG -->|"いいえ"| LOOP
    LOG --> LOOP
    LOOP -->|"完走"| REST["CaptureAnchor を元の位置へ"]
    REST --> EB["EndBake"]
    EB --> DONE["完了ログ<br/>レベルとアセットを保存"]
```

**`CheckBakePreconditions()` が見る 5 つの条件**

1. `BakeDataAsset` が割り当てられている
2. ボリュームがワールドに存在する
3. バウンズが全軸で 0 より大きい
4. `TargetGridSpacing` が 0 より大きい
5. 点数が 50,000 以下（1 点あたり 6 回のブロッキング GPU 読み戻しなので）

いずれも `LogOcclusionBake` に Error を出して `false` を返します。
`BakeOcclusion()` の先頭はこの 1 行だけです。

**`CaptureAnchor` を使う理由**: 格子点へ動かすのは非ルートの子コンポーネントで、
ボリュームのブラシ自身ではありません。**配置したボリュームはベイク中一切動きません。**
走査が終わったらアンカーも元の相対位置へ戻します。トランジェントでないコンポーネントなので、
最後の格子点に置き去りにすると保存したレベルに余計なオフセットが焼き付きます。

**`bBuildMask = false`**: ベイクは開放率だけが欲しいので、クロスマスクは作りません。

### 実行時に読む

`Bake/OcclusionBakeData.h/.cpp`。Content Browser から作る `UDataAsset` です。

**ベイク側の 3 つの関数**

| 関数 | 中身 |
|---|---|
| `BeginBake(Origin, CellSize, Dimensions)` | 点数を 64bit で検算し、`int32` を超えるか 0 以下なら `Dimensions` を `(0,0,0)` にして中断。通れば全点 `1.0`（全開放）で `Init` |
| `WriteSample(GridCoord, OpenFraction)` | **平坦化の前に**各軸を範囲検査。範囲外の座標が別セルの有効インデックスに着地しません |
| `EndBake()` | `bIsBaked = true`、`LastBakeTime` 記録、`MarkPackageDirty()` |

平坦化は `Index = X + Y * DimX + Z * DimX * DimY`。

**読み取り側** — `SampleOpenFraction(WorldLocation)`

```mermaid
flowchart TD
    IN["SampleOpenFraction(WorldLocation)"] --> V{"IsValidGrid()"}
    V -->|"いいえ"| OPEN["1.0 を返す（全開放）"]
    V -->|"はい"| G["各軸 (World - GridOrigin) / CellSize"]
    G --> Z{"CellSize が<br/>ほぼ 0?"}
    Z -->|"はい"| Z0["その軸は 0 扱い（除算を回避）"]
    Z -->|"いいえ"| CL
    Z0 --> CL["[0, Dim-1] にクランプ"]
    CL --> FL["floor と +1（上限で止める）で<br/>8近傍を決める"]
    FL --> LERP["X → Y → Z の3段 Lerp"]
    LERP --> OUT["開放率を返す"]
```

クランプはバウンズ外の**平坦な外挿**になります（配列の外を読みません）。
ベイク中に一度も書かれなかったセルは `1.0`（全開放）のままで、
`FCubeFaceAggregator` の「未サンプル = 開放」規約と揃います。

`IsValidGrid()` は `bIsBaked` と**次元とサンプル配列長の整合**の両方を見ます。
次元と配列が食い違っているアセットは「未ベイク」として読まれます。

**`UBakedOcclusionCheckComponent`**（`Components/BakedOcclusionCheckComponent.h/.cpp`）

```cpp
float UBakedOcclusionCheckComponent::SampleRawOcclusion()
{
    if (BakeDataAsset == nullptr)            { /* 0.0 + 1度だけ警告 */ }
    else if (!BakeDataAsset->IsValidGrid())  { /* 0.0 + 1度だけ警告 */ }
    else { RawOcclusion = 1.0f - BakeDataAsset->SampleOpenFraction(GetComponentLocation()); }
}
```

警告は**「一度きり」ではなく「原因ごとに一度」**です。アセットは実行時に割り当てられるので、
「未設定」を報告し終えたコンポーネントが、後から渡されたものが「未ベイク」だと
報告できる必要があります。

### ベイクの制約

- ベイクは**エディタ専用**で、パッケージ済みゲームでは走りません。事前に焼いて
  `UOcclusionBakeData` を同梱してください
- 進捗ダイアログはありません（`UnrealEd` に依存していないため）。進捗は
  `LogOcclusionBake` に 100 点ごとに出ます
- グリッドは**軸平行のみ**（回転非対応）。GI / Lightmass ボリュームと同じ簡略化です
- ベイク後は**レベルと `UOcclusionBakeData` アセットの両方を保存**してください

キャプチャリグはベイクを跨いで再利用しますが、`CubemapResolution`（`>= 1` にクランプ）と
`SkyDistance`（同じく `>= 1`）はベイク毎に再検査します。どちらかを編集すると
キャプチャ前にレンダーターゲットを作り直し、`MaxViewDistanceOverride` を再適用します。
2 回目のベイクが古いリグのまま、編集後の `SkyDistance` を開放判定閾値に使うことを防ぎます。

### デバッグ表示

`bShowDebugGrid`（`Occlusion|Debug`）で、ボリューム範囲と格子点をエディタビューポートに
ライブ表示します。**PIE は不要**です（ビューポートが Realtime モードでありさえすれば）。
`ShouldTickIfViewportsOnly()` が `bShowDebugGrid` を返すことで実現しています。

```mermaid
flowchart TD
    T["Tick"] --> F{"bShowDebugGrid?"}
    F -->|"いいえ"| END["何もしない"]
    F -->|"はい"| BOX["DrawDebugBox<br/>バウンズを緑枠で"]
    BOX --> N{"点数 > 5000?"}
    N -->|"はい"| W["枠だけ表示<br/>警告を1度ログ"]
    N -->|"いいえ"| D{"BakeDataAsset が<br/>IsValidGrid()?"}
    D -->|"いいえ"| Y["全点を黄色で描く"]
    D -->|"はい"| C["各点を OpenFraction で着色<br/>MakeRedToGreenColorFromScalar"]
```

`BakeDataAsset` に**読める**ベイク結果がある時は、各格子点が `OpenFraction` で
着色されます（緑 = 開放、赤 = 遮蔽）。専用ビューアを作らずにベイク結果を確認できる、
プローブ風のプレビューです。

未設定・未ベイク・ベイク済みだが読めない場合は一律の黄色にフォールバックします。
プレビューが問い合わせるのは `UOcclusionBakeData::IsValidGrid()` で、
これは `SampleOpenFraction()` が通るゲートと同じものです。
次元とサンプル配列が食い違うアセットは「未ベイク」として読まれ、
`SampleOpenFraction()` の全開放フォールバックによって一面緑に塗られることはありません。

5,000 点の描画上限を超えると枠だけになり、`LogOcclusionBake` に
サンプル数と `TargetGridSpacing` を上げる案を添えた警告を **1 度だけ**出します
（点数が変わるまで再ログしません）。

---

## 方式3: Lightmass プローブ

同じ問いに答える 3 番目の方法で、これだけは**自分で何も測りません**。
レベルのライティングビルドが既に生成したものを読みます。

Lightmass はベイクしたプローブ毎に次を保存します。

- **スカイベントノーマル** — ベクトルの**長さ**がその点から見える空の割合（ベイク済みスカイ AO）
- **ディレクショナルライトの遮蔽項** — `0` = 完全に影、`1` = ディレクショナルライトが届く

どちらも任意の世界座標で CPU から読めます。他の 2 方式が苦労して測っているものが、
まさにこれです。

### プローブソースを解決する

```mermaid
flowchart TD
    S["FOcclusionProbeSampler::Sample"] --> P{"PreferredSource"}
    P -->|"Auto"| VL1["VolumetricLightmap を試す"]
    VL1 -->|"成功"| OK["OutSample へコミット"]
    VL1 -->|"失敗"| VS1["VolumeLightingSamples を試す"]
    VS1 -->|"成功"| OK
    VS1 -->|"失敗"| NONE["None<br/>false を返す"]
    P -->|"VolumetricLightmap"| VL2["VolumetricLightmap のみ<br/>フォールバックなし"]
    P -->|"VolumeLightingSamples"| VS2["VolumeLightingSamples のみ<br/>フォールバックなし"]
    VL2 --> OK
    VS2 --> OK
    OK --> CH{"解決先が<br/>前回と違う?"}
    CH -->|"はい"| LG["LogOcclusionProbe に1行"]
    CH -->|"いいえ"| RET["返す"]
    LG --> RET
```

各試行は**自分専用の `Candidate` へ読み、成功した時だけ `OutSample` へコミット**します。
失敗したソースが半端に書いた値がフォールバック側の結果へ漏れることはありません。
`IOcclusionProbeSource` は失敗時にサンプルを未規定のまま残してよい契約なので、
実装側に「触らないこと」を要求せずに済みます。

ログは**解決先が変わった時だけ**出ます。毎サンプル出したりしません。

### ソース1: ボリュメトリックライトマップ

`Probe/VolumetricLightmapProbeSource.h/.cpp`。
`World Settings > Lightmass > Volume Lighting Method = Volumetric Lightmap`（既定）のブリックデータを
`UMapBuildDataRegistry` 経由で読みます。エンジン自身の CPU 経路
（`Runtime/Renderer/Private/LightMapRendering.cpp` の `InterpolateVolumetricLightmap()`）に倣っています。

```mermaid
flowchart TD
    A["Sample(World, WorldLocation)"] --> SL{"IsStaticLightingAllowed()"}
    SL -->|"いいえ"| F["false"]
    SL -->|"はい"| L["PersistentLevel を優先、次に他レベル"]
    L --> R["UMapBuildDataRegistry::Get"]
    R --> B["GetLevelPrecomputedVolumetricLightmapBuildData<br/>(LevelBuildDataId)"]
    B --> IN{"Bounds.IsInside<br/>(WorldLocation)?"}
    IN -->|"いいえ"| F
    IN -->|"はい"| VX{"BrickSize > 0 かつ<br/>インダイレクションテクスチャの<br/>長さが一致?"}
    VX -->|"いいえ"| F
    VX -->|"はい"| IC["ComputeIndirectionCoordinate"]
    IC --> SI["SampleIndirectionTexture<br/>→ BrickOffset, BrickSize"]
    SI --> BT["ComputeBrickTextureCoordinate"]
    BT --> SK{"SkyBentNormal 層の<br/>長さが一致?"}
    SK -->|"はい"| SKR["FilteredVolumeLookup&lt;FColor&gt;<br/>xyz * 2 - 1 → 長さ<br/>SkyVisibility"]
    SK -->|"いいえ"| DS
    SKR --> DS{"DirectionalLightShadowing 層の<br/>長さが一致?"}
    DS -->|"はい"| DSR["FilteredVolumeLookup&lt;uint8&gt;<br/>→ DirectionalLightShadowing"]
    DS -->|"いいえ"| ANY
    DSR --> ANY{"どちらか読めた?"}
    ANY -->|"いいえ"| F
    ANY -->|"はい"| OK["bValid = true"]
```

**スカイベントノーマルの復号はシェーダ側に合わせています。**
`VolumetricLightmapShared.ush` の `GetVolumetricLightmapSkyBentNormal()` と同じ `xyz * 2 - 1` です。
上記 CPU 経路の方はバイアス除去を省いているので、そちらには倣っていません。

**ブリックが見つかることと、値が読めることは別です。** 各ブリック層は
GPU へアップロードされた時点で個別に破棄されます。スカイベントノーマル層も
ディレクショナル遮蔽層も読めない場合、このソースは**全開放のサンプルではなく失敗を返します**。
そのおかげで `Auto` がスパースサンプル側へ落ち、本当に読めないベイクは
黙って開放と読まれる代わりにログに残ります。

**長さ検査**: すべての層は `VoxelLayerExtent::HasFullVoxelData()`
（`Probe/VoxelLayerExtent.h/.cpp`）を通してからインデックスします。
`SampleIndirectionTexture()` と `FilteredVolumeLookup()` は**自前の境界検査を一切しない**ので、
層の次元と一致しないバッファは Shipping で末尾を超えて読まれます。
ボクセル数は 64bit で掛けるので、大きなブリック次元が短いバッファの長さに
偶然一致する値へラップすることもありません。

### ソース2: スパースボリュームライティングサンプル

`Probe/VolumeLightingSampleProbeSource.h/.cpp`。
`Volume Lighting Method = Sparse Volume Lighting Samples` の八分木を
`ULevel::PrecomputedLightVolume->InterpolateIncidentRadiancePoint()` 経由で読みます。

```mermaid
flowchart TD
    A["Sample"] --> SL{"IsStaticLightingAllowed()"}
    SL -->|"いいえ"| F["false"]
    SL -->|"はい"| U{"Volume != null かつ<br/>IsAddedToScene() かつ<br/>IntersectBounds()?"}
    U -->|"いいえ"| F
    U -->|"はい"| I["InterpolateIncidentRadiancePoint"]
    I --> W{"AccumulatedWeight ><br/>KINDA_SMALL_NUMBER?"}
    W -->|"いいえ"| F
    W -->|"はい"| N["累積重みで正規化<br/>FIndirectLightingCache と同じ方法"]
    N --> OK["SkyVisibility = ベントノーマル長<br/>DirectionalLightShadowing<br/>bValid = true"]
```

累積した出力を累積重みで割る正規化は、エンジンの `FIndirectLightingCache` と同じです。

### 遮蔽値に落とす

`UProbeOcclusionCheckComponent::SampleRawOcclusion()`。

```cpp
const float SkyOcclusion = Sample.bHasSkyVisibility ? (1.0f - Sample.SkyVisibility) : 0.0f;
const float DirectionalOcclusion = 1.0f - Sample.DirectionalLightShadowing;
```

**`OcclusionMetric`** で選びます。

| 値 | 式 | 使いどころ |
|---|---|---|
| `SkyVisibility`（既定） | `1 - スカイベントノーマル長` | キャプチャ方式の開放率に最も近い。**定常スカイライトが必要** |
| `DirectionalLightShadowing` | `1 - 遮蔽項` | 空可視性ではなく「頭上に屋根があるか」に反応。スカイライト不要 |
| `MaxOcclusion` | 上記 2 つの大きい方 | より保守的な屋内判定 |

`bHasSkyVisibility` が偽なら `SkyOcclusion` は 0（開放）になります。
このフラグが偽の時の `SkyVisibility` は信頼できない値です。

### 前提条件と制約

- **レベルのライティングがビルドされていること。** `r.AllowStaticLighting=0`
  （完全動的な Lumen 構成）ではベイク済みプローブデータが**そもそも存在せず**、
  コンポーネントは全開放を報告して 1 度だけ警告します。
  警告文もその旨を明示します（読まれるはずのないライティングの再ビルドを促しません）。

  > **このプロジェクトは `Config/DefaultEngine.ini` で `r.AllowStaticLighting=False` を設定しています。**
  > つまり素の状態では、**4 方式のうちこれだけが何もしません**。
  > 方式1・方式2・方式4 はそのまま動きます。静的ライティングを有効化してライティングを
  > ビルドするのはプロジェクト全体のレンダリング方針の決定（Lumen 構成が手放しているもの）なので、
  > 判断は利用者に委ねます。

- **`SkyVisibility` には定常スカイライトが必要です。** Lightmass はスカイライトが
  存在する時だけスカイベントノーマル層を生成します。無い場合は 1 度警告して
  サンプルを開放として扱います。スカイライト無しのレベルでは
  `OcclusionMetric` を `DirectionalLightShadowing` に切り替えてください。

- **クックビルド**: ボリュメトリックライトマップの CPU コピーは GPU アップロード後に
  破棄されます（エンジンが `bNeedsCPUAccess = GIsEditor` を設定）。
  つまりこのソースはエディタと PIE では動きますが、パッケージ済みデスクトップビルドでは動きません。
  出荷ビルドでは `Volume Lighting Method` を `Sparse Volume Lighting Samples` にして
  ライティングを再ビルドしてください。八分木の方はクック後も CPU 側に残ります。

- **専用サーバ**: 4 方式のうち**これだけが専用サーバで動きません**。
  理由は上のクック事情ではありません（スパースサンプルの八分木はクックを生き延びます）。
  読み取りは `FPrecomputedLightVolume::IsAddedToScene()` を通り、
  エンジン内で `AddToScene()` を呼ぶ唯一の箇所（`ULevel::InitializeRenderingResources`、
  `Level.cpp:3752`）が `FApp::CanEverRender()` の内側にあります。これは `UE_SERVER`、
  `IsRunningDedicatedServer()`、`-nullrhi` のいずれでも false を返します
  （`Core/Public/Misc/App.h:400`）。到達したとしても `AddToScene()` は
  ワールドが `FScene` を持つ時だけボリュームを「追加済み」と記録し、
  レンダラ無しのサーバはそれを持ちません。

  同じ `-nullrhi` の条項によって、このコンポーネントは**ヘッドレス自動テスト環境でも
  全開放を報告します**。だからここにはテストがありません。

- ベントノーマルの長さは**コサイン重み付きの空可視性**項であって、立体角の開放率ではありません。
  `EnclosedThreshold` / `OpenThreshold` は他方式と同じ既定値ですが、再調整が必要になり得ます。
  同じアクターに `URuntimeOcclusionCheckComponent` も付けて 2 つの `OcclusionRatio` を
  並べて見るのが一番早い校正方法です。

- Distance Field AO と Lumen もソース候補として検討しましたが**使えません**。
  どちらも完全に GPU 上にあり、CPU から読める点ごとの値を持ちません。

### デバッグ表示

`GetDebugDetail()` が画面表示の行末に**実際に解決したソース名**を足します。

```cpp
return FString::Printf(TEXT("  Source=%s"), LexToString(ProbeSampler.GetResolvedSourceType()));
```

`Auto` を設定している時に、実際どちらが読まれているのかがこれで分かります。

`DrawMethodDebug()` はサンプル点を `DrawDebugPoint`（半径 12）で、
遮蔽率に応じて着色します（緑 = 開放、赤 = 遮蔽）。

---

## 方式4: スフィアトレース

`Components/TraceOcclusionCheckComponent.h/.cpp`。
4 番目の方式で、**レンダラにもライティングビルドにも触らない唯一の方式**です。

自分の世界座標から球状に物理ライントレースを飛ばし、遮蔽された割合をそのまま生の遮蔽値にします。
純粋な CPU コリジョン処理なので、レンダラ無しの専用サーバで動き、GPU 時間を一切使いません。
**実行時もオフラインも** GPU を使わない点が、方式2 との本質的な違いです
（専用サーバ対応そのものではありません）。

### 方向を生成する

`Trace/SphereTraceDirections.h/.cpp`。フィボナッチ（黄金角）球面配置です。

```cpp
const double GoldenAngle = UE_DOUBLE_PI * (3.0 - FMath::Sqrt(5.0));

for (int32 Index = 0; Index < NumDirections; ++Index)
{
    const double Z = 1.0 - 2.0 * (Index + 0.5) / NumDirections;
    const double RingRadius = FMath::Sqrt(FMath::Max(0.0, 1.0 - Z * Z));
    const double Azimuth = GoldenAngle * Index;
    OutDirections.Emplace(RingRadius * FMath::Cos(Azimuth), RingRadius * FMath::Sin(Azimuth), Z);
}
```

**どの個数でも均等に散る**のが利点です。緯度経度グリッドのように極へ密集しません。
`EnsureDirections()` は `Max(4, NumTraceDirections)` と現在の件数を比べ、
違っていれば作り直します（毎サンプル再生成しません）。

### 2 つのトレース経路

```mermaid
flowchart TD
    SR["SampleRawOcclusion"] --> ED["EnsureDirections"]
    ED --> M{"bUseAsyncTrace"}

    M -->|"false（同期）"| S1["残っている結果を破棄"]
    S1 --> S2["SampleSync<br/>N本を LineTraceTestByChannel"]
    S2 --> S3["各本の線分と遮蔽フラグを記録"]
    S3 --> S4["ComputeBlockedFraction<br/>Blocked / Directions.Num()"]
    S4 --> S5["即座に返す"]

    M -->|"true（非同期）"| A1{"HasResult?"}
    A1 -->|"はい"| A2["TakeResult<br/>線分を MoveTemp で引き取る"]
    A1 -->|"いいえ"| A3
    A2 --> A3{"IsBatchInFlight?"}
    A3 -->|"いいえ"| A4["StartAsyncBatch<br/>N本を AsyncLineTraceByChannel"]
    A3 -->|"はい"| A5
    A4 --> A5["LastRawOcclusion を返す<br/>（1サンプル前の値）"]
```

非同期経路は結果を**後続のサンプルで**受け取るので、`OcclusionRatio` は常に
1 サンプル分古い測定を追います。`SmoothingSpeed` がこの遅延を吸収します。

**バッチの寿命管理**: `FTraceBatch` は `TSharedPtr` で持ち、
`FTraceDelegate::CreateSP` 経由でバインドします。バッチ進行中にコンポーネントが
破棄されても、コールバックが来なくなるだけでダングリングしません。

### バッチを数える

`Trace/TraceBatchCounters.h/.cpp`。UE のトレース型から切り離してあるので
**ワールド無しでテストできます**。

```cpp
void FTraceBatchCounters::SetIssuedCount(int32 InIssuedCount)
{
    IssuedCount = InIssuedCount;
    if (IssuedCount <= 0) { bComplete = true; return; }   // 1本も出なければ即完了
    UpdateCompletion();
}
```

**`AsyncLineTraceByChannel` はトレースを拒否できます。** そのため
`SetIssuedCount()` に渡すのは「要求した本数」ではなく `Handle.IsValid()` だった
**実際に発行できた本数**です。

```cpp
int32 IssuedCount = 0;
for (const FVector& Direction : Directions)
{
    const FTraceHandle Handle = World.AsyncLineTraceByChannel(EAsyncTraceType::Test, ...);
    if (Handle.IsValid()) { ++IssuedCount; }
}
CurrentBatch->Counters.SetIssuedCount(IssuedCount);
```

方向数でシードする実装は、全トレースがキューに入る限り完璧に動きます。
1 本でも入らなかった時だけ壊れ、そして `IsBatchInFlight()` が**二度と下りなくなり**、
コンポーネントは最後の値で固まります。ログも出ず、ビルドも成功します。
だから[テスト](#テスト)で空バッチを固定しています。

`GetBlockedFraction()` は**発行数**で割ります。発行数 0 なら 0（全開放）を返します。

各トレースの完了は `FHitResult::GetFirstBlockingHit(Datum.OutHits) != nullptr` で
遮蔽の有無を判定します。

### フィルタリング

| プロパティ | 既定値 | 意味 |
|---|---|---|
| `NumTraceDirections` | 64 | 1 サンプルあたりの方向数（`ClampMin=4`） |
| `TraceDistance` | 20,000 uu | キャプチャ方式の `SkyDistance` に相当 |
| `TraceChannel` | `ECC_Visibility` | 使うコリジョンチャンネル |
| `bTraceComplex` | false | per-poly コリジョンでトレースする |
| `bIgnoreOwner` | true | オーナー自身を除外 |
| `IgnoredActors` | — | 追加で除外するアクター |

`MakeQueryParams()` が `SCENE_QUERY_STAT(TraceOcclusionCheck)` を含む
`FCollisionQueryParams` を組み立て、同期・非同期の両経路が同じものを使います。

### 方式1 との違い

| | 方式1: シーン深度キャプチャ | 方式4: トレース |
|---|---|---|
| 何が遮蔽になるか | 描画されるものすべて（コリジョン不要） | **コリジョンだけ** |
| 解像度 | 6 × 16 × 16 = 1,536 方向 | `NumTraceDirections`（既定 64） |
| コスト | GPU: 6 回のシーン描画 | **CPU のみ**、GPU 時間 0 |
| 専用サーバ | × | **○** |

コリジョンを持たない装飾メッシュ・フォリッジ・パーティクル・半透明ジオメトリは、
視覚的にオーナーを囲んでいてもトレースは貫通します。逆に**見えないブロッキングボリュームは
完全な遮蔽として読まれます**。2 つのコンポーネントは設計上一致せず、
レベルがコリジョン無しの装飾に頼るほど差は開きます。
閾値は他方式と同じ既定値ですが、再調整を前提にしてください。
1 つのアクターに両方付けて `bShowDebug` の出力を見比べるのが一番早い方法です。

### デバッグ表示

`DrawMethodDebug()` が、トレースした全方向を `DrawDebugLine` で描きます
（赤 = 遮蔽、緑 = 貫通）。

**線分は測定そのものから来ています。** 同期・非同期の両経路が各トレースの
始点・終点・遮蔽フラグを `FTraceOcclusionLine` として記録するので、
**描画は 1 本もトレースを発行しません**。

```cpp
/** トレース1本の結果。デバッグ描画が計測をやり直さずに済むよう、線分ごと保持する。 */
struct FTraceOcclusionLine
{
    FVector Start = FVector::ZeroVector;
    FVector End = FVector::ZeroVector;
    bool bBlocked = false;
};
```

記録は `NumTraceDirections` 個の再利用配列 1 本のコストで、**`bShowDebug` でゲートしていません**。
どちらの経路も遮蔽フラグは既に計算していて、記録しなければ捨てるだけだからです。

**方向インデックスではなく線分そのものを持つ理由**は非同期経路で 2 つあります。

1. 完了は発行順に返らない
2. バッチは**発行した時点でオーナーが立っていた場所**から出ており、
   それは線を描く時に立っている場所ではない

（2 は実際に潜んでいたバグです。以前は `GetComponentLocation()` から描いていたため、
移動中は線が実際の測定位置からずれていました。）

**遮蔽率は常に `FTraceBatchCounters` から来ます。記録した線分から数えません。**
遮蔽率は**発行数**で割る必要があり、`AsyncLineTraceByChannel` が拒否したトレースは
線分を残さないためです。

---

## テスト

コンポーネントが共有する純粋ロジックを **9 件**の自動テストで固めています。
すべて `WITH_DEV_AUTOMATION_TESTS` 下でのみコンパイルされます。

すべてのテストは「**壊れてもビルドが通り、普通のレベルでは正しく動いてしまう**」
種類のバグを狙っています。

| テスト | 対象 | 壊れた時に起きること |
|---|---|---|
| `OcclusionCheck.OcclusionSmoothing` | `FOcclusionSmoothing` | 閾値帯での状態保持、1 遷移 1 回の通知、逆順閾値、補間のオーバーシュート |
| `OcclusionCheck.CubeFaceAggregator` | 深度テクセル → 開放率の縮約 | 「未サンプル = 開放」のシード、面の再投入が加算ではなく置換、`FaceSize` 変更での再構築、範囲外面番号の拒否 |
| `OcclusionCheck.CubeFaceDepth` | `WriteMask` の 6 テーブル | **デバッグ画像だけが静かに狂う**（遮蔽率は正しいまま） |
| `OcclusionCheck.SphereTraceDirections` | フィボナッチ球面配置 | 単位長・重複なし・両極到達・ベクトル和がほぼ 0。半球に偏ると遮蔽率にバイアスが乗る |
| `OcclusionCheck.OcclusionBakeData` | グリッドの契約 | 未ベイクが全開放、`int32` を超える点数の拒否、平坦化**前**の範囲検査、トリリニアのクランプ |
| `OcclusionCheck.CubeFaceCaptureRig` | 6 面の固定向き | **測定方向が間違うだけ**で、キャプチャは描画され比率も妥当に見える |
| `OcclusionCheck.OcclusionBakeGrid` | グリッド算術と配置 | 飽和の失敗で大きなボリュームが**負の点数**にラップし、上限をすり抜けて終わらないベイクを始める |
| `OcclusionCheck.TraceBatchCounters` | 非同期バッチの計数と完了 | 空バッチで `IsBatchInFlight()` が二度と下りず、コンポーネントが最後の値で固まる |
| `OcclusionCheck.VoxelLayerExtent` | ボリュメトリックライトマップの長さ検査 | 普通のレベルでは正しく読め、**誰もテストしないレベルでだけ**領域外を読む |

### いくつか補足

**`CubeFaceDepth`** は 2 段構えです。まず構造的不変条件（各面がちょうど 1 セルを埋める =
反転・回転の連鎖が 2 テクセルを 1 ピクセルに潰したりセルの外へ逃げたりしない、
2 面が同じセルを主張しない、色が各テクセルの開放/遮蔽と一致する、
別の `FaceSize` 用のマスクは触らない）を見ます。

構造だけでは**セル内の向き**が見えないので、既知のオフセットに 1 テクセルだけ遮蔽を置き、
それが着地するマスク画素を 6 面分ハードコードした期待値と突き合わせます
（テーブルから再計算すると同義反復になるため）。
`FacePostRotateFlipX` の Back エントリを反転させると、**その面の画素が 1 列だけ動きます**。
かつて気づかずに通っていたのが、まさにこの種の変更です。

**`CubeFaceCaptureRig`** は各軸を**軸ごとに数えます**。合計だけでは
「6 個一致した」ことしか言えず、それは軸が重複していても満たされてしまいます。
`FRotationMatrix::MakeFromXZ` は傾いた up を黙って直交化するので、
forward と up が単位長で直交していることも確認します。

**`OcclusionBakeGrid`** は `ForEachPoint()` が **Z → Y → X 順**で各座標を
ちょうど 1 回訪れることも固定します。この順序は `WriteSample()` が呼ばれる順序なので、
ループのネストを逆にすると**同じ点集合が違うセルに焼かれ**、しかも件数はすべて合います。

### ヘッドレス実行

```
UnrealEditor-Cmd.exe <path>\OcclusionCheck.uproject -ExecCmds="Automation RunTests OcclusionCheck; Quit" -unattended -nopause -nullrhi
```

またはエディタの Session Frontend の `OcclusionCheck` から。

**エディタは先に閉じてください。** `UnrealEditor-OcclusionCheck.dll` を掴んでいるので、
起動中はビルドがリンクできません。

ヘッドレス実行は**結果を標準出力に出しません**（stdout に出るのは UBT の SDK 検証だけです）。
結果は `Saved/Logs/OcclusionCheck.log` に書かれます。

- `LogAutomationController` の行が各テストを `Test Completed. Result={Success}` または `{Fail}` で報告
  （失敗時はアサーション内容とソース行を示します）
- 実行の最後に `**** TEST COMPLETE. EXIT CODE: 0 ****`

---

## ログ

ログカテゴリは 5 つです。

| カテゴリ | 宣言場所 | 運ぶもの |
|---|---|---|
| `LogOcclusionCheck` | `Shared/OcclusionStateUpdate.h` | **4 方式共通**。平滑化後の状態と状態変化 |
| `LogOcclusionBake` | `Bake/OcclusionBakeVolume.h` | ベイクの拒否理由、進捗、デバッグ描画上限 |
| `LogBakedOcclusion` | `Components/BakedOcclusionCheckComponent.h` | アセット未設定・未ベイク |
| `LogProbeOcclusion` | `Components/ProbeOcclusionCheckComponent.h` | ベイクデータ無し、静的ライティング無効、スカイベントノーマル層欠如 |
| `LogOcclusionProbe` | `Probe/OcclusionProbeSource.h` | 解決したプローブソースの変化 |

コンポーネントが**自分の平滑化済み状態について報告するものは共通カテゴリ 1 本**に集約しています。

```
LogOcclusionCheck: Verbose: RuntimeOcclusionCheckComponent: OcclusionRatio=0.82 bIsEnclosed=1
LogOcclusionCheck: Enclosure state changed on RuntimeOcclusionCheckComponent: Enclosed
```

方式ごとに分けなかったのは、**`UE_LOG` がカテゴリを引数で受け取れない**ためです。
受け取れる `UE_LOG_REF` は `Logging/LogMacros.h` で
`DO NOT USE ... will be deprecated in a future release` と明記されています。
カテゴリが伝えていた情報は、メッセージ中にコンポーネント名を入れることで置き換えました。

集約前は 4 つのコンポーネントが同じ 14 行を各々持ち、
4 つのログカテゴリのうち 2 つはそれ以外に何も運んでいませんでした。

---

## コメント規約

`Source/OcclusionCheck/` のコメントは 1 つの規則に従います。
**日本語 1 行、宣言の直前のみ。** それ以外は書きません。

適用前は 3,034 行のコードに対して 1,247 行のコメントがありました。現在は **297 行**です。

**1 行が付くもの**

| 対象 | 置き場所 |
|---|---|
| クラス / 構造体 / enum / namespace / デリゲート | 宣言の直上 |
| 関数 | `.h` の宣言の直上。`.cpp` にしか存在しない関数（無名 namespace のヘルパ）はそこに |
| `UPROPERTY` / enum 値 / データメンバ | 宣言の直上（Unreal が Details パネルのツールチップとして出すので、消すとエディタが説明を失う） |

**付かないもの**

- 関数本体の中身。ブロックコメント・単独の `//`・行末の `//` すべて
- 2 行目。複数行の doc ブロックと `@param` / `@return` タグは撤去済み
- `.h` で説明済みの関数の `.cpp` 側定義
- エンジンソースのパスや行番号への言及

行は「**何を**」だけを書き、「**なぜ**」は書きません。
設計の根拠 —— `FCubeFaceDepth::WriteMask` の 6 つの向きテーブルがエンジンの
`CalcCubeFaceTransform` からどう導かれるか、`MaxViewDistanceOverride` が far クリップではなく
カリング距離である理由、`bFiniteFarPlane` を採用しなかった理由、
このプロジェクトで方式3 が全開放を報告する理由 —— は
**`docs/articles/occlusion.md`** に置き、ソースには書きません。

唯一の例外は全ファイル先頭の著作権表示で、これは英語のままです。
自作のファイルは `// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.`、
Unreal Engine のテンプレート由来のファイルは `// Copyright Epic Games, Inc. All Rights Reserved.` です。

---

## 旧クラスからの移行

過去のリファクタリングで削除・改名したクラスがあります。**Blueprint とレベルは
ソースから自動修正できないので、手作業での付け替えが必要です。**

| 旧 | 新 | 対応 |
|---|---|---|
| `USyncRuntimeOcclusionComponent` | `URuntimeOcclusionCheckComponent` | 削除済み。`bUseAsyncReadback = false` に相当 |
| `UAsyncRuntimeOcclusionComponent` | `URuntimeOcclusionCheckComponent` | 削除済み。`bUseAsyncReadback = true` に相当 |
| `URuntimeOcclusionComponent` | `URuntimeOcclusionCheckComponent` | 改名 |
| `UOcclusionBakeVolumeComponent` | `AOcclusionBakeVolume` | コンポーネントから配置アクターへ変更 |
| `FCubeDepthFaceReduction` | `FCubeFaceDepth` | 改名・責務分割（`CountOpen` / `WriteMask`） |

いずれかを参照していた Blueprint（例: `BP_ThirdPersonCharacter`）はロード時に
そのコンポーネント参照を失います。Blueprint エディタで
`URuntimeOcclusionCheckComponent` を追加し直し、公開プロパティ
（`SkyDistance`、`MinCaptureMoveDistance`、`bUseAsyncReadback` など）を再設定してください。

`UOcclusionBakeVolumeComponent` が置かれていたレベルは、そのコンポーネントを失います。
`AOcclusionBakeVolume` を配置し、`TargetGridSpacing`、`BakeDataAsset`、
ブラックリスト設定、そして旧 `BoxExtent` の代わりにブラシサイズを再設定してください。

---

## ライセンス

MIT ライセンスで提供するのは、ShiromiSasami が独自に作成したソースコードだけです。リポジトリ全体が MIT ライセンスというわけではありません。

| 対象 | ライセンス |
|---|---|
| `Source/OcclusionCheck/` の自作コード（先頭行が `Copyright (c) 2026 ShiromiSasami` のファイル） | [MIT License](LICENSE) |
| Unreal Engine とそのテンプレート由来のコード・アセット・設定（改変したものも含む） | [Unreal Engine EULA](https://www.unrealengine.com/eula/unreal) |

ファイルごとの区分は [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) にあります。
