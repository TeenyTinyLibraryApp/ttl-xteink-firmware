// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include "apps/AppRegistry.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;

// Home's News / Blog boxes (TTL layer), under the book card on Home screen 1: one box per app with the widget on
// (Settings > Teeny Tiny Library > Home screen) showing the article to continue, or a random unread one. Each box:
// the feed's source (news source or blog name) at the top left in the small font, then the title wrapped to 2
// lines. 1 px rounded border; a part-read article fills a 3 px line along the top border; the focused box is
// light gray. No widgets = no space taken.
namespace apps {

// Height of the boxes and the gaps between them (0 without widgets).
int widgetsHeight(const GfxRenderer& renderer, const HomeRows& rows);
// Height of one box (for touch hit-tests).
int widgetBoxHeight(const GfxRenderer& renderer);
// Draws the boxes from area.y down; focus = index into rows, or -1.
void drawWidgets(const GfxRenderer& renderer, const Rect& area, const HomeRows& rows, int focus);

}  // namespace apps
