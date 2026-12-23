// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <SdCardFontRegistry.h>

#include <cstddef>
#include <cstdint>

// UI fallback sizes for .cpfont families (TTL 0.19.7). A family may ship no file at an exact UI size
// (e.g. NotoSansTamil from 12 pt up): the UI size then borrows the family's nearest size, so 8 pt and
// 10 pt UI text (Home News / Blogs boxes) still gets the Tamil glyphs instead of '?' diamonds.
namespace ttl {

inline uint8_t uiFallbackPointSize(const SdCardFontFamilyInfo& family, const uint8_t wanted) {
  if (family.findFile(wanted)) return wanted;
  const SdCardFontFileInfo* nearest = family.findNearestSize(wanted);
  return nearest ? nearest->pointSize : wanted;
}

// True when ids[i] repeats an earlier entry: several UI sizes can share one font, unload it only once.
inline bool cpfontUiIdSeenBefore(const int* ids, const size_t i) {
  for (size_t j = 0; j < i; ++j) {
    if (ids[j] == ids[i]) return true;
  }
  return false;
}

}  // namespace ttl
