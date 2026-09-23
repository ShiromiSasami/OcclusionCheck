# UEのオクルージョンチェック（囲まれ判定）についてのメモ

アクタが屋内・洞窟・橋の下のように遮蔽物に囲まれているのか、それとも空の下にいるのかを実行時に判定する仕組みのこと。BGM やリバーブの切り替え、雨・雪パーティクルの抑制、屋内でだけ効く演出の出し分けなどに使います。

**UE 5.8**
**C++20 / DX12 (SM6)**
**JetBrains Rider（ビルドは MSVC 14.50）**

[:contents]

## オクルージョンチェックとは

ここで言うオクルージョンチェックは、レンダラの Occlusion Culling（描画を省くための可視判定）ではなく、**「この地点はどれくらい空が見えているか」を数値で出す**仕組みのことです。出力は 2 つだけです。

- `OcclusionRatio` — 0.0（完全に開けている）〜 1.0（完全に囲まれている）
- `bIsEnclosed` — 上をしきい値で 2 値化した状態。変化したときに `OnEnclosureStateChanged` が飛ぶ

ゲーム側が実際に使うのはほぼ後者で、`OcclusionRatio` は調整とデバッグ用です。

問題は「空の見え具合」をどう測るかで、今回は**測り方の違う4つの方式**を同じインタフェースの下に実装しました。測り方だけが違い、その後の処理は共通です。

## フロー

### 全体像

測り方だけを差し替えられる形にしてあります。どの方式を選んでも、出てくるのは 0〜1 の生の遮蔽率 1 つで、その後の扱いは完全に共通です。

```mermaid
flowchart LR
    A["周囲を描いて<br/>空の見え方を数える"] --> R
    B["事前に焼いた<br/>格子を読む"] --> R
    C["ライティングビルドの<br/>副産物を読む"] --> R
    D["光線を飛ばして<br/>遮られた割合を数える"] --> R
    R["生の遮蔽率<br/>0.0 開放 〜 1.0 囲まれ"] --> P["共通の後処理"]
```

左の4つが方式1〜4に対応します。新しい測り方を足したくなっても、右側には手を入れません。

### 共通の骨格

その「共通の後処理」の中身がこれです。

```mermaid
flowchart TD
    T["一定間隔で自分の位置を評価する"] --> M["生の遮蔽率を測る"]
    M --> S["時間方向に平滑化する"]
    S --> H{"2本のしきい値のどこにいるか"}
    H -->|"上を超えた"| E["囲まれとする"]
    H -->|"下を割った"| O["開放とする"]
    H -->|"2本の間"| K["前の状態を保つ"]
    E --> C{"状態が変わったか"}
    O --> C
    K --> C
    C -->|"変わった"| N["イベントを通知する"]
    C -->|"変わらない"| Z["何もしない"]
```

言葉にするとこうなります。

1. `SampleInterval` ごとに、自分の位置で**生の遮蔽率**を測る（ここだけが方式ごとに違う）
2. 生の値を `FInterpTo` で平滑化して `OcclusionRatio` にする
3. `EnclosedThreshold` / `OpenThreshold` の 2 本のしきい値でヒステリシスをかけ、`bIsEnclosed` を決める
4. 状態が変わったときだけデリゲートを飛ばす

2〜4 は `Shared/OcclusionSmoothing.h/.cpp` の 1 関数に切り出してあり、4 つのコンポーネントが同じものを呼びます。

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

しきい値を 2 本に分けているのは、1 本だと境界上で `bIsEnclosed` がばたつき、BGM が高速に切り替わるような事故になるからです。`Max` / `Min` で上下の辺を取り直しているのは、2 つの値を逆に設定されたときの保険です。逆のまま素通しすると「前の状態を保持する帯」が消えて、ヒステリシスが**無言で**ただの 1 本しきい値に退化します。プロパティの値自体は範囲内に見えるので、これは気づきにくい壊れ方です。

### 「未サンプル＝開放」という約束

4方式に共通するもう一つの決めごとが、**まだ測れていないものは開放として扱う**という点です。キャプチャが 1 面失敗した、ベイクデータが未生成、ライティングが未ビルド——こういうとき遮蔽 0（開けている）に倒します。

逆に倒すと「実際は外にいるのに屋内判定が解除されない」形で詰まり、原因も分かりません。開放に倒れていれば「効いていない」とすぐ分かります。

## 実践/実装

### 環境構築

- **エンジン**: Unreal Engine 5.8（`OcclusionCheck.uproject` の `EngineAssociation`）
- **言語**: C++20（UBT の応答ファイル `Intermediate/Build/.../*.rsp` に `/std:c++20`）
- **グラフィックス API**: DirectX 12 / Shader Model 6（`Config/DefaultEngine.ini` の
  `DefaultGraphicsRHI=DefaultGraphicsRHI_DX12`、`+D3D12TargetedShaderFormats=PCD3D_SM6`）
- **IDE**: JetBrains Rider（コンパイラは Visual Studio 18 Community の MSVC 14.50.35737。
  ビルドログの `Using Visual Studio ... toolchain` 行で確認）
- **ビルド設定**: `DefaultBuildSettings = BuildSettingsVersion.V7` /
  `IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8`（`Source/*.Target.cs`）
- **プラグイン**: 追加なし（テンプレート既定のまま）
- **記事に影響する設定**: `Config/DefaultEngine.ini` で `r.AllowStaticLighting=False`。
  Lumen 構成のため静的ライティングを焼かない前提で、これが後述の方式3に効いてきます

C++ モジュールは 1 つだけです。`Build.cs` の依存は `Core` / `CoreUObject` / `Engine` に、
シーンキャプチャの読み戻しで使う `RHI` / `RenderCore` を足すだけで足ります。

```csharp
// Source/OcclusionCheck/OcclusionCheck.Build.cs
PublicDependencyModuleNames.AddRange(new string[] {
    "Core", "CoreUObject", "Engine", "RHI", "RenderCore"
});
```

以下、方式ごとに見ていきます。

### 方式1: シーン深度のキューブマップで測る

本命です。アクタの周囲 6 方向をシーン深度でキャプチャし、**深度が `SkyDistance` 以上のテクセル＝空が見えている**として、その割合を数えます。既定は 1 面 16x16、`SkyDistance` は 20,000uu なので、6 面で 1536 方向ぶんの「空が見えるか」を毎回測っていることになります。

キャプチャ側の設定はこれだけです。

```cpp
// Source/OcclusionCheck/CubeDepth/CubeFaceCaptureRig.cpp
void FCubeFaceCaptureRig::ConfigureFaceCaptureDefaults(USceneCaptureComponent2D* Capture, float SkyDistance)
{
	Capture->CaptureSource = SCS_SceneDepth;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->MaxViewDistanceOverride = SkyDistance;
	Capture->FOVAngle = 90.0f;
}
```

`SkyDistance` が far クリップと「空とみなす深度」の**両方**を兼ねている点が要で、片方だけ更新されると全テクセルが空と判定されたり、その逆になったりします。そのため実装では読み出しを 1 箇所（`GetEffectiveSkyDistance()`）に通し、0 以下も弾いています。

`USceneCaptureComponentCube` ではなく、ワールド軸に固定した `USceneCaptureComponent2D` を 6 本並べているのは意図的です。キューブキャプチャは常に 6 面まとめて描くので、「1 トリガーにつき 1 面だけ」という省コストモードが作れません。

### 方式1の読み戻し: 同期と非同期

GPU で描いた深度を CPU に持ってくるところが、この方式で一番厄介です。経路は 2 つあります。

- `bUseAsyncReadback = false` — その場で読む。結果は即座に得られる代わりにゲームスレッドが止まる
- `bUseAsyncReadback = true`（既定）— コピーを積み、揃ったフレームで読む。止まらない代わりに数フレーム遅れる

厄介なのは後者です。ここだけは登場人物が 2 人（ゲームスレッドとレンダースレッド）いて、順序そのものが主題になります。

```mermaid
sequenceDiagram
    participant G as ゲームスレッド
    participant R as レンダースレッド
    G->>R: 周囲を描いて、結果の取り出しを依頼する
    R-->>G: 積んだことだけ返す（中身はまだ無い）
    loop 毎フレーム
        G->>G: 取り出せる状態か確認する
    end
    R->>R: 取り出して数える
    R-->>G: 数えた結果を渡す
    G->>G: 平滑化以降の共通処理へ
```

実装上は、同期側が `ReadLinearColorPixels()` でその場で読むだけなのに対し、非同期側は `FRHIGPUTextureReadback` にコピーを積み、`IsReady()` を毎フレーム見て、揃ったフレームで読みます。

非同期側は、`Lock()` / `Unlock()` がレンダースレッドでしか安全でないため、実際の読み出しと集計は `ENQUEUE_RENDER_COMMAND` の中で行い、結果だけをクリティカルセクション越しにゲームスレッドへ渡しています。

ここで実装上ハマりやすいのが、**フェンスは `EnqueueCopy` の中でしかクリアされない**ことです。コピーを積む前に `IsReady()` を見ると、前回のコピーの signalled のままのフェンスを読んでしまい、まだ GPU コピーが起きていない面を集計してしまいます。「コピーを積み終えたか」を別フラグで持ち、それを見てから `IsReady()` に進む必要がありました。

もう 1 つ、`EnqueueCopy` が失敗する経路（BeginPlay 直後、レンダーターゲットにまだ RHI テクスチャが無い）も塞いでいます。失敗したことを記録しておかないとフェンスが永久に signalled にならず、その面が in-flight のまま居座って以降のキャプチャが全部止まります。

### 方式2: エディタで焼いて、実行時はルックアップだけにする

静的な地形が相手なら、毎フレーム測る必要はありません。`AOcclusionBakeVolume` をレベルに置いてブラシで範囲を囲み、`TargetGridSpacing` 間隔のグリッド各点で**方式1と同じ 6 面キャプチャ**を回して、開放率を `UOcclusionBakeData`（`UDataAsset`）に書き込みます。

実行時は `UBakedOcclusionCheckComponent` が自分の位置でそのグリッドを三線形補間して読むだけで、シーンキャプチャも GPU 読み戻しも発生しません。

ベイクは 50,000 点で打ち切ります（1 点につき 6 回のブロッキング読み戻しなので、際限なく回すと帰ってきません）。実装上の注意としては、点数の見積もりを int32 で掛けると**桁溢れして上限を下回り**、終わらないベイクが始まってしまうので、64bit で計算して飽和させています。

キャプチャ位置は、ボリュームのブラシ本体ではなく子の `CaptureAnchor` コンポーネントを動かします。ボリューム自体を動かすと配置が壊れますし、アンカーは transient ではないので、ベイク後に元位置へ戻さないと**ズレがレベルに保存されます**。

### 方式3: Lightmass が焼いたプローブを間借りする

ライティングビルド済みのレベルなら、実は同じ情報がもう存在します。Lightmass はプローブごとに

- **sky bent normal** — そのベクトルの**長さ**が、その地点から見える空の割合（ベイク済みスカイ AO）
- **directional light shadowing** — 0 が完全に影、1 がディレクショナルライトが届く

を持っていて、どちらも CPU から読めます。`UProbeOcclusionCheckComponent` はこれを読むだけなので、コストは 1 サンプルあたり三線形補間 1 回です。キャプチャもベイクアセットも要りません。

読み出し元は 2 つあり（World Settings の Volume Lighting Method に対応）、`Auto` は volumetric lightmap を先に試してから sparse volume lighting samples に落ちます。sky bent normal のデコードは、CPU 側の実装ではなくシェーダ（`VolumetricLightmapShared.ush` の `GetVolumetricLightmapSkyBentNormal()`、`xyz * 2 - 1`）に合わせています。エンジンの CPU パスはバイアス除去を省いているためです。

制約が多い方式でもあります。ライティングビルドが必須、`SkyVisibility` を使うなら Stationary な Sky Light も必須、さらに volumetric lightmap の CPU コピーはクック時に捨てられる（`bNeedsCPUAccess = GIsEditor`）ので、パッケージ build では sparse 側でないと読めません。**このプロジェクトは `r.AllowStaticLighting=False` なので、4方式のうちこれだけは何もしません。**

### 方式4: 物理トレースで測る

レンダラにもライティングビルドにも触らない方式です。`UTraceOcclusionCheckComponent` が自分の位置から球状に線トレースを撃ち、ブロックされた割合をそのまま生の遮蔽率にします。

方向は Fibonacci（黄金角）球で生成します。緯度経度グリッドだと極に点が集まって、上下を過剰に重く見積もってしまうためです。

```cpp
// Source/OcclusionCheck/Trace/SphereTraceDirections.cpp
const double GoldenAngle = UE_DOUBLE_PI * (3.0 - FMath::Sqrt(5.0));

for (int32 Index = 0; Index < NumDirections; ++Index)
{
	// +0.5 で各帯の中心に置く。最初と最後の方向が極に貼り付かず、赤道対称も保てる
	const double Z = 1.0 - 2.0 * (Index + 0.5) / NumDirections;
	const double RingRadius = FMath::Sqrt(FMath::Max(0.0, 1.0 - Z * Z));
	const double Azimuth = GoldenAngle * Index;

	OutDirections.Emplace(RingRadius * FMath::Cos(Azimuth), RingRadius * FMath::Sin(Azimuth), Z);
}
```

黄金角を double で、しかもループ外で 1 回だけ求めているのは、方位角がこれを `NumDirections` 回積算するからです。float の誤差だと最後の方の方向が目に見えてずれます。

非同期トレース（既定 on）では、バッチの状態を `TSharedPtr` に置き、`FTraceDelegate::CreateSP` 経由で渡しています。`CreateSP` は弱参照しか持たないので、飛行中にコンポーネントが破棄されてもコールバックが呼ばれないだけで、解放済みメモリを踏みません。

ここでの学びは「発行に失敗した分を数えない」ことでした。完了数を比較する母数に**要求した本数**を入れると、1 本でもキューに入らなかった瞬間にコールバックが足りず、バッチが永久に飛行中のまま固まります。実際に発行できた本数を数えて母数にしています。

## おまけ: どれを使うか

| | 方式1 キャプチャ | 方式2 ベイク | 方式3 プローブ | 方式4 トレース |
|---|---|---|---|---|
| 何が遮るか | 描画されるもの全部 | 同左（ベイク時点） | ライティングビルドの結果 | **コリジョンのみ** |
| 動く遮蔽物 | 追従する | 追従しない | 追従しない | 追従する |
| 実行時コスト | GPU 6 描画 | 補間 1 回 | 補間 1 回 | CPU トレース `NumTraceDirections` 本 |
| 事前準備 | 不要 | ベイク必須 | ライティングビルド必須 | 不要 |
| 専用サーバ | × | ○ | ○ | **○** |

方式1と方式4は同じ質問に別の答えを返します。コリジョンを持たない装飾メッシュ・フォリッジ・パーティクル・半透明は、見た目に囲まれていてもトレースは素通りしますし、逆に見えないブロッキングボリュームはトレースだけが遮蔽として数えます。**これは仕様どおりの不一致**で、どちらが正しいかはゲーム側が「見た目で囲まれているか」と「物理的に囲まれているか」のどちらを求めているかで決まります。

## 余談

4方式を作ってみて一番効いたのは、実は測り方ではなく「未サンプルは開放に倒す」「しきい値は 2 本」という共通の約束の方でした。方式ごとに失敗の仕方がまるで違う（GPU コピーが積めない、ベイクが空、ライティング未ビルド、トレースがキューに入らない）のに、倒す方向を揃えておくと、症状が「なぜか常に開放」に統一されて追いやすくなります。

逆に、無言で閉じる方向に倒れる不具合は本当に厄介でした。`SkyDistance` が 0 になると全テクセルが空扱いになる、という類のものは、プロパティを眺めても値が範囲内なので気づけません。この手の「範囲内に見えるのに壊れている」設定をどこで潰すかは、まだしばらく悩みそうです。
