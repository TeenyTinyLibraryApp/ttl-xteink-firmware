// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/HomeWidgets.h"

#include <GfxRenderer.h>

#include <cstdio>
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
constexpr int kBorder = 1;  // thin, like the theme's list outlines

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
    int textY = y + kPadY;
    if (row.progress > 0) {  // part-read: how far, top right
      char tag[8];
      std::snprintf(tag, sizeof(tag), "%u%%", static_cast<unsigned>(row.progress));
      renderer.drawText(SMALL_FONT_ID, x + width - kPadX - renderer.getTextWidth(SMALL_FONT_ID, tag), textY, tag, true);
    }
    if (row.source[0] != '\0') {
      const std::string source =
          renderer.truncatedText(SMALL_FONT_ID, row.source, width - 2 * kPadX - (row.progress > 0 ? 48 : 0));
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
