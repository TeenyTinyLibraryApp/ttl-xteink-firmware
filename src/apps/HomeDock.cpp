// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/HomeDock.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "apps/AppIcon.h"
#include "fontIds.h"

namespace apps {
namespace {

constexpr int kPad = 4;
constexpr int kRadius = 6;
constexpr int kBadgeOut = 4;                        // the badge sits on the box's top-right corner
constexpr int kIconRow = kIconBox + 2 * kBadgeOut;  // box + badge overhang

int widgetLine(const GfxRenderer& renderer) { return renderer.getLineHeight(UI_10_FONT_ID) + 2 * kPad; }
int nameLine(const GfxRenderer& renderer) { return renderer.getLineHeight(SMALL_FONT_ID) + kPad; }

void drawBadge(const GfxRenderer& renderer, const int right, const int top, const HomeRow& row) {
  if (row.badge == 0) {
    if (row.dot) renderer.fillRect(right - 8, top, 8, 8, true);
    return;
  }
  char text[4];
  std::snprintf(text, sizeof(text), "%u", static_cast<unsigned>(row.badge));
  const int w = renderer.getTextWidth(SMALL_FONT_ID, text) + 8;
  const int h = renderer.getLineHeight(SMALL_FONT_ID);
  renderer.fillRoundedRect(right - w, top, w, h, h / 2, Color::Black);
  renderer.drawText(SMALL_FONT_ID, right - w + 4, top, text, false);
}

}  // namespace

int dockHeight(const GfxRenderer& renderer, const HomeRows& rows) {
  if (rows.count == 0) return 0;
  return rows.widgets * widgetLine(renderer) + nameLine(renderer) + kIconRow + kPad;
}

void drawDock(const GfxRenderer& renderer, const Rect& area, const HomeRows& rows, const int focus) {
  const int height = dockHeight(renderer, rows);
  if (height == 0) return;
  int y = area.y + area.height - height;
  const int side = area.x + 2 * kPad;
  const int width = area.width - 4 * kPad;
  // Widgets: one unread article per app; Confirm opens it.
  for (int i = 0; i < rows.widgets; ++i) {
    const HomeRow& row = rows.rows[i];
    if (focus == i) renderer.fillRoundedRect(side, y, width, widgetLine(renderer), kRadius, Color::LightGray);
    const std::string text = renderer.truncatedText(UI_10_FONT_ID, row.label, width - 4 * kPad);
    renderer.drawText(UI_10_FONT_ID, side + 2 * kPad, y + kPad, text.c_str(), true);
    y += widgetLine(renderer);
  }
  // The dock: the focused icon's name on the line above, then the boxes, evenly spaced.
  const int icons = rows.count - rows.widgets;
  const int dockFocus = focus - rows.widgets;
  if (dockFocus >= 0 && dockFocus < icons) {
    const std::string name = renderer.truncatedText(SMALL_FONT_ID, rows.rows[rows.widgets + dockFocus].label, width);
    renderer.drawCenteredText(SMALL_FONT_ID, y, name.c_str(), true);
  }
  y += nameLine(renderer) + kBadgeOut;
  const int gap = icons > 0 ? std::max(kPad, (area.width - icons * kIconBox) / (icons + 1)) : 0;
  int x = area.x + (area.width - icons * kIconBox - (icons - 1) * gap) / 2;
  for (int i = 0; i < icons; ++i, x += kIconBox + gap) {
    const HomeRow& row = rows.rows[rows.widgets + i];
    drawBoxedIcon(renderer, x, y, row.icon, i == dockFocus);
    drawBadge(renderer, x + kIconBox + kBadgeOut, y - kBadgeOut, row);
  }
}

}  // namespace apps
