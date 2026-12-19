// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/** 遮蔽率がヒステリシス閾値を跨いで囲まれ/開放状態が変化した時、状態遷移毎に1回だけ発火する。 */
UDELEGATE()
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEnclosureStateChanged, bool, bIsEnclosed);
