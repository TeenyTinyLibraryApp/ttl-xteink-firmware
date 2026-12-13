// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <FreeInkUICore.h>

#include <array>
#include <cstdint>
#include <vector>

#include "apps/AppIconBits.h"

class GfxRenderer;
namespace tta {
struct AppEntry;
}

// App icons for every screen that shows an app (TTL layer). The art always comes from the app's package
// (System/icon.bin, so third-party apps bring their own), else the built-in art its manifest "icon" names.
// The firmware draws the frame: the same rounded box for every dock icon, and one "icon + name" line.
namespace apps {

inline constexpr int kIconBox = 52;  // dock box: 3 px rounded border, the 32 px icon centred

// Teeny Tiny Library (Teeny's face), flash-resident.
extern const uint8_t kTtlIcon[kIconBytes];
// Built-in art for a manifest "icon" name (Blocks when unknown).
const uint8_t* builtinIcon(const char* name);
// The app's package icon turned upright into `buf`, else the built-in art for `manifestIcon` (nullptr:
// read from the app's manifest). Returns the bits to draw (`buf` or flash art).
const uint8_t* appIcon(const char* id, const char* manifestIcon, uint8_t* buf);

freeink::ui::BitmapRef iconRef(const uint8_t* bits);
// Small gear for "this row opens the app's settings" (value slot of a list row).
const freeink::ui::BitmapRef& gearRef();

// `scale` > 1 draws every icon pixel as a scale x scale block (the Home tiles).
void drawIconBits(const GfxRenderer& renderer, int x, int y, const uint8_t* bits, int scale = 1);
// The dock tile: kIconBox square at (x, y), filled light gray when focused.
void drawBoxedIcon(const GfxRenderer& renderer, int x, int y, const uint8_t* bits, bool focused);
// One line: the 32 px icon, then the name (truncated to fit `width`); centred in `width` when `centred`.
// Returns the line height.
int drawIconName(const GfxRenderer& renderer, int fontId, int x, int y, int width, const uint8_t* bits,
                 const char* name, bool centred);

// The icons of a list of apps (Settings lists), loaded once; row i draws ref(i).
class AppIconSet {
 public:
  void load(const std::vector<tta::AppEntry>& apps);
  freeink::ui::BitmapRef ref(size_t index) const;
  void clear();

 private:
  std::vector<std::array<uint8_t, kIconBytes>> bits_;
  std::vector<const uint8_t*> art_;
};

}  // namespace apps
