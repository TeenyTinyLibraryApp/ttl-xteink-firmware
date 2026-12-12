// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include "apps/AppRegistry.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;

// Home's bottom band (TTL layer), drawn under the menu: widget lines, then one line with the focused dock
// icon's name, then the dock: every app in the same rounded box (Teeny Tiny Library first), evenly spaced,
// with unread badges. Reads only the prebuilt HomeRows: no I/O while painting.
namespace apps {

// Height the band needs (0 when there is nothing to show).
int dockHeight(const GfxRenderer& renderer, const HomeRows& rows);
// Draws the band at the bottom of `area`; `focus` = index into rows (widgets, then dock), or -1.
void drawDock(const GfxRenderer& renderer, const Rect& area, const HomeRows& rows, int focus);

}  // namespace apps
