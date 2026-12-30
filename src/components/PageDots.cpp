// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "components/PageDots.h"

#include <GfxRenderer.h>

#include <algorithm>

namespace {
constexpr int kRadius = 3;
constexpr int kPitch = 14;

// Filled or outlined disc, scanline by scanline (no allocation).
void disc(const GfxRenderer& renderer, const int cx, const int cy, const bool filled) {
  for (int dy = -kRadius; dy <= kRadius; ++dy) {
    int dx = 0;
    while ((dx + 1) * (dx + 1) + dy * dy <= kRadius * kRadius + 1) ++dx;
    if (filled) {
      renderer.drawLine(cx - dx, cy + dy, cx + dx, cy + dy, true);
    } else {
      if (dx <= 1 || dy == -kRadius || dy == kRadius) {
        renderer.drawLine(cx - dx, cy + dy, cx + dx, cy + dy, true);
      } else {
        renderer.drawPixel(cx - dx, cy + dy, true);
        renderer.drawPixel(cx + dx, cy + dy, true);
      }
    }
  }
}
}  // namespace

int pageCountFor(const int count, const int perPage) {
  if (count <= 0 || perPage <= 0) return 1;
  return (count + perPage - 1) / perPage;
}

int pageForTop(const int top, const int perPage, const int pageCount) {
  if (perPage <= 0 || pageCount <= 1) return 0;
  return std::clamp((std::max(0, top) + perPage / 2) / perPage, 0, pageCount - 1);
}

void drawPageDots(const GfxRenderer& renderer, const int x, const int centreY, const int spanH, const int pageCount,
                  const int current) {
  if (pageCount <= 1) return;
  int pitch = kPitch;
  if (spanH > 0 && pitch * (pageCount - 1) + 2 * kRadius > spanH) {
    pitch = std::max(2 * kRadius + 1, (spanH - 2 * kRadius) / (pageCount - 1));
  }
  int cy = centreY - pitch * (pageCount - 1) / 2;
  for (int i = 0; i < pageCount; ++i) {
    disc(renderer, x, cy, i == current);
    cy += pitch;
  }
}
