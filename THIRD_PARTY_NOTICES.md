# ライセンスの対象範囲と第三者のコード・アセット

このリポジトリには、ライセンスの異なるファイルが含まれています。「MIT License の対象」に挙げていないファイルは、MIT ライセンスでは提供していません。

## MIT License の対象

ShiromiSasami が独自に作成したソースコードです。[LICENSE](LICENSE) に従います。

- `Source/OcclusionCheck/` の C++ ソース。ただし、次の節に挙げるファイルを除きます。

対象のファイルは、先頭行が `// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.` です。

## Epic Games / Unreal Engine

Unreal Engine とそのテンプレートに由来するファイルです。改変したものも含めて MIT ライセンスの対象外で、[Unreal Engine EULA](https://www.unrealengine.com/eula/unreal) に従います。既存の著作権表示は維持します。

- テンプレート由来の定型コード
  - `Source/OcclusionCheck.Target.cs`
  - `Source/OcclusionCheckEditor.Target.cs`
  - `Source/OcclusionCheck/OcclusionCheck.Build.cs`
  - `Source/OcclusionCheck/OcclusionCheck.cpp`
  - `Source/OcclusionCheck/OcclusionCheck.h`
- `Content/` のマップ、Blueprint、UE マネキン（Manny／Quinn）などのアセット。改変した `BP_ThirdPersonCharacter` やマップも含みます（次の節の 2 ファイルを除く）。
- `Config/` と `OcclusionCheck.uproject` のプロジェクト設定。

## どちらにも含めないもの

- `Content/ThirdPerson/Blueprints/BakeDataAsset.uasset` と `NewDataAsset.uasset` は、このプロジェクトで作成したデータです。ソースコードではないため、MIT ライセンスの対象には含めていません。

このプロジェクトのビルドと実行には Unreal Engine が必要です。エンジンの利用には Unreal Engine EULA が適用されます。
