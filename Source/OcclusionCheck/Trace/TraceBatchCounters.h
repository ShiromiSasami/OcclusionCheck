// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/** 発行済み・完了・遮蔽トレース数を数え、バッチの完了を判定する。 */
struct OCCLUSIONCHECK_API FTraceBatchCounters
{
	/** 1件のトレース結果を記録する。ゲームスレッド専用。 */
	void NotifyTraceCompleted(bool bBlocked);

	/** 発行済みトレース数を確定する。全トレース発行後に1度だけ呼ぶこと。 */
	void SetIssuedCount(int32 InIssuedCount);

	/** 発行済みトレースが全て完了したか。 */
	bool IsComplete() const { return bComplete; }

	/** 遮蔽されたトレースの割合 [0,1]。発行数が0なら全天可視として0を返す。 */
	float GetBlockedFraction() const;

private:
	void UpdateCompletion();

	int32 IssuedCount = 0;
	int32 CompletedCount = 0;
	int32 BlockedCount = 0;
	bool bComplete = false;
};

/** 遮蔽数と総数から遮蔽率を計算する。総数が0なら0(全天可視)を返す。 */
OCCLUSIONCHECK_API float ComputeBlockedFraction(int32 BlockedCount, int32 TotalCount);
