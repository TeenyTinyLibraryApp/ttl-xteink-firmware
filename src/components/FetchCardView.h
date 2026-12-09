// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include "ttl/TtlSyncSession.h"

class GfxRenderer;

// The fetch run's card (host API v4), laid out like a newspaper front page: the app's 1-bit logo
// (when one is on the card) centred above the centred caption, then the text centred with the app's
// one big word drawn big and the rest smaller (never below UI_12; Tamil uses the Tamil font).
void drawFetchCard(const GfxRenderer& renderer, int x, int y, int width, int height, const TtlFetchCard& card);
