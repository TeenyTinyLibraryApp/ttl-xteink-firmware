// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/HomeDock.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "fontIds.h"

namespace apps {
namespace {

constexpr int kIcon = 32;
constexpr int kCell = 56;     // dock cell width
constexpr int kIconRow = 44;  // icon + selection padding
constexpr int kPad = 4;
constexpr int kRadius = 6;

int bottomCount(const HomeRows& rows) { return rows.count - rows.menuRows; }
int widgetLine(const GfxRenderer& renderer) { return renderer.getLineHeight(UI_10_FONT_ID) + 2 * kPad; }
int nameLine(const GfxRenderer& renderer) { return renderer.getLineHeight(SMALL_FONT_ID) + kPad; }

void drawBadge(const GfxRenderer& renderer, const int right, const int top, const HomeRow& row) {
  if (row.badge == 0) {
    if (row.dot) renderer.fillRect(right - 7, top, 7, 7, true);
    return;
  }
  char text[4];
  std::snprintf(text, sizeof(text), "%u", static_cast<unsigned>(row.badge));
  const int w = renderer.getTextWidth(SMALL_FONT_ID, text) + 6;
  const int h = renderer.getLineHeight(SMALL_FONT_ID);
  renderer.fillRect(right - w, top, w, h, false);
  renderer.drawRect(right - w, top, w, h, true);
  renderer.drawText(SMALL_FONT_ID, right - w + 3, top, text, true);
}

}  // namespace

int dockHeight(const GfxRenderer& renderer, const HomeRows& rows) {
  if (bottomCount(rows) <= 0) return 0;
  return rows.widgets * widgetLine(renderer) + nameLine(renderer) + kIconRow;
}

void drawDock(const GfxRenderer& renderer, const Rect& area, const HomeRows& rows, const int focus) {
  const int height = dockHeight(renderer, rows);
  if (height == 0) return;
  int y = area.y + area.height - height;
  const int side = area.x + 2 * kPad;
  const int width = area.width - 4 * kPad;
  // Widgets: one unread article per app; Confirm opens it.
  for (int i = 0; i < rows.widgets; ++i) {
    const HomeRow& row = rows.rows[rows.menuRows + i];
    if (focus == i) renderer.fillRoundedRect(side, y, width, widgetLine(renderer), kRadius, Color::LightGray);
    const std::string text = renderer.truncatedText(UI_10_FONT_ID, row.label, width - 4 * kPad);
    renderer.drawText(UI_10_FONT_ID, side + 2 * kPad, y + kPad, text.c_str(), true);
    y += widgetLine(renderer);
  }
  // The dock: centred icons, the focused one's name on the line above.
  const int first = rows.menuRows + rows.widgets;
  const int icons = rows.count - first;
  const int dockFocus = focus - rows.widgets;
  if (dockFocus >= 0 && dockFocus < icons) {
    const std::string name = renderer.truncatedText(SMALL_FONT_ID, rows.rows[first + dockFocus].label, width);
    renderer.drawCenteredText(SMALL_FONT_ID, y, name.c_str(), true);
  }
  y += nameLine(renderer);
  int x = area.x + (area.width - icons * kCell) / 2;
  for (int i = 0; i < icons; ++i, x += kCell) {
    const HomeRow& row = rows.rows[first + i];
    if (i == dockFocus) renderer.fillRoundedRect(x + 2, y, kCell - 4, kIconRow, kRadius, Color::LightGray);
    const int iconX = x + (kCell - kIcon) / 2;
    const int iconY = y + (kIconRow - kIcon) / 2;
    if (row.icon) renderer.drawIcon(row.icon, iconX, iconY, kIcon);
    drawBadge(renderer, x + kCell - 2, y, row);
  }
}

}  // namespace apps
