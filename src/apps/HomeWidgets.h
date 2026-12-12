// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include "apps/AppRegistry.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;

// Home's widget boxes (TTL layer), between the current-book area and the menu: one box per app with the
// widget on and an unread item (Settings > Teeny Tiny Library > Home screen). Each box: the feed's source
// (news source or blog name) at the top left in the tiny font, then the item's title wrapped to 2 lines,
// "..." on line 2. Thin rounded border, the focused box filled light gray. No widgets = no space taken.
namespace apps {

// Height of the widget band including the gaps around it (0 without widgets).
int widgetsHeight(const GfxRenderer& renderer, const HomeRows& rows);
// Draws the boxes from `area.y` down; `focus` = index into rows, or -1.
void drawWidgets(const GfxRenderer& renderer, const Rect& area, const HomeRows& rows, int focus);

}  // namespace apps
