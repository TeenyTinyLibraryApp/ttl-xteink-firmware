// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/HomeWidgets.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <string>
#include <vector>

#include "fontIds.h"

namespace apps {
namespace {

constexpr int kLines = 2;  // Raja 12 Dec: 2 title lines per box so more menu rows fit
constexpr int kPadX = 12;
constexpr int kPadY = 6;
constexpr int kGap = 8;  // between the boxes, and below the band
constexpr int kRadius = 8;
constexpr int kBorder = 1;        // thin, like the theme's list outlines
constexpr int kAccent = 4;        // thicker left border
constexpr int kProgressLine = 3;  // the progress line on the top border

int sourceLine(const GfxRenderer& renderer) { return renderer.getLineHeight(SMALL_FONT_ID); }
int titleLine(const GfxRenderer& renderer) { return renderer.getLineHeight(UI_10_FONT_ID); }
int boxHeight(const GfxRenderer& renderer) { return 2 * kPadY + sourceLine(renderer) + kLines * titleLine(renderer); }

}  // namespace

int widgetsHeight(const GfxRenderer& renderer, const HomeRows& rows) {
  if (rows.widgets == 0) return 0;
  return rows.widgets * boxHeight(renderer) + (rows.widgets - 1) * kGap;
}

void drawWidgets(const GfxRenderer& renderer, const Rect& area, const HomeRows& rows, const int focus) {
  const int height = boxHeight(renderer);
  const int x = area.x;
  const int width = area.width;
  int y = area.y;
  for (int i = 0; i < rows.widgets; ++i, y += height + kGap) {
    const HomeRow& row = rows.rows[i];
    if (focus == i) renderer.fillRoundedRect(x, y, width, height, kRadius, Color::LightGray);
    renderer.drawRoundedRect(x, y, width, height, kBorder, kRadius, true);
    // Left accent: a thicker left border, corners included.
    renderer.fillRect(x, y + kRadius, kAccent, height - 2 * kRadius, true);
    renderer.drawRoundedRect(x, y, 2 * kRadius, 2 * kRadius, kAccent, kRadius, true, false, false, false, true);
    renderer.drawRoundedRect(x, y + height - 2 * kRadius, 2 * kRadius, 2 * kRadius, kAccent, kRadius, false, false,
                             true, false, true);
    // Progress: a thin line along the top border, filled from the left for the part read.
    if (row.progress > 0) {
      const int span = width - 2 * kRadius;
      renderer.fillRect(x + kRadius, y, span * std::min<int>(row.progress, 100) / 100, kProgressLine, true);
    }
    int textY = y + kPadY;
    if (row.source[0] != '\0') {
      const std::string source = renderer.truncatedText(SMALL_FONT_ID, row.source, width - 2 * kPadX);
      renderer.drawText(SMALL_FONT_ID, x + kPadX, textY, source.c_str(), true);
    }
    textY += sourceLine(renderer);
    const std::vector<std::string> lines = renderer.wrappedText(UI_10_FONT_ID, row.title, width - 2 * kPadX, kLines);
    for (const std::string& line : lines) {
      renderer.drawText(UI_10_FONT_ID, x + kPadX, textY, line.c_str(), true);
      textY += titleLine(renderer);
    }
  }
}

}  // namespace apps
