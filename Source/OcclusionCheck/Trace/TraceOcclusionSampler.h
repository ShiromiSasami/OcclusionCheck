// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

class UWorld;
struct FCollisionQueryParams;

/** トレース1本の結果。デバッグ描画が計測をやり直さずに済むよう、線分ごと保持する。 */
struct FTraceOcclusionLine
{
	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	bool bBlocked = false;
};

/** 原点から複数方向へラインをトレースし、遮蔽された割合を返す。同期・非同期の両経路を提供。 */
class OCCLUSIONCHECK_API FTraceOcclusionSampler
{
public:
	FTraceOcclusionSampler();
	~FTraceOcclusionSampler();

	/** 同期版。OriginからDirections各方向へTraceDistance分トレースし、遮蔽率 [0,1] を返す。 */
	float SampleSync(const UWorld& World, const FVector& Origin, const TArray<FVector>& Directions,
		float TraceDistance, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params);

	/** 非同期版。1バッチ分のトレースを発行する。 */
	void StartAsyncBatch(UWorld& World, const FVector& Origin, const TArray<FVector>& Directions,
		float TraceDistance, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params);

	/** バッチが発行中でまだ全トレースが返っていないか。 */
	bool IsBatchInFlight() const;

	/** 完了した結果が受け取り待ちか。 */
	bool HasResult() const;

	/** 直近完了バッチの遮蔽率 [0,1] を取り出してクリアする。 */
	float TakeResult();

	/** 直近に完了した計測のトレース1本ごとの結果。描画専用で、遮蔽率の算出には使わない。 */
	const TArray<FTraceOcclusionLine>& GetLastLines() const { return LastLines; }

private:
	struct FTraceBatch;

	/** TSharedPtrで保持し、サンプラー破棄後もダングリングしないようCreateSP()経由で束縛する。 */
	TSharedPtr<FTraceBatch> CurrentBatch;

	/** 最後に完了した計測の線分。発行に失敗したトレースは含まれないので本数から遮蔽率は出せない。 */
	TArray<FTraceOcclusionLine> LastLines;
};
