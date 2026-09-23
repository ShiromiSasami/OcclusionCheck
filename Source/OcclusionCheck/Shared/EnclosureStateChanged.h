// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Broadcast by an occlusion component when its smoothed occlusion ratio crosses a hysteresis
 * threshold, flipping the enclosed/open state. Fired once per state transition, not every sample.
 *
 * Exposed as a BlueprintAssignable property so Blueprint graphs can bind to it directly. This is a
 * public contract shared across occlusion components, so it lives in its own header rather than
 * alongside the smoothing implementation helper (FOcclusionSmoothing).
 */
UDELEGATE()
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEnclosureStateChanged, bool, bIsEnclosed);
