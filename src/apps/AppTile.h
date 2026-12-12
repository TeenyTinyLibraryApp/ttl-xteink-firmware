// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>

#include "components/themes/BaseTheme.h"

// App tiles shared by Home and the Apps page: row text (badge, marks) and custom 32x32 icons. A screen
// lends its icon bitmaps to the theme for one draw with IconSlots; a row asks for slot i with
// iconSlot(i), and the theme's icon lookup calls slotIcon() for those values (no I/O while painting).
namespace apps {

inline constexpr size_t kIconSlots = 18;  // 16 apps + TTL + spare

// The flash-resident Teeny Tiny Library tile icon (book + Wi-Fi arcs), drawIcon layout.
extern const uint8_t kTtlIcon[128];
// Generic app icon (2x2 tiles) for an app package without System/icon.bin.
extern const uint8_t kAppIcon[128];

// Theme hook: the lent bitmap for an AppIcon value, else nullptr.
const uint8_t* slotIcon(UIIcon icon);
// The UIIcon value that draws slot `index` (fallback when index is out of range).
UIIcon iconSlot(size_t index, UIIcon fallback);

// Lends `icons` (nullptr entries allowed) to the theme while it lives.
class IconSlots {
 public:
  IconSlots(const uint8_t* const* icons, size_t count);
  ~IconSlots();
  IconSlots(const IconSlots&) = delete;
  IconSlots& operator=(const IconSlots&) = delete;
};

// "Name (5) •": badge when > 0; marks: " \u2022" (pin / update dot) and " *" (update for an app).
void tileLabel(char* out, size_t capacity, const char* name, uint8_t badge, const char* mark);

}  // namespace apps
