// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>

// App icon bits (pure, host-tested). Every TTL screen keeps app icons in one upright layout: 32x32,
// row-major, MSB first, 0 = ink (the freeink Mask1 / Icon convention). A package's System/icon.bin is in
// the rotated drawIcon layout (pack-tta.py: bitmap row r, column c lands at x = 31 - r, y = c), so it is
// turned upright once, when it is read.
namespace apps {

inline constexpr int kIconSize = 32;
inline constexpr size_t kIconBytes = 128;

inline void uprightIcon(const uint8_t* packed, uint8_t* out) {
  for (int y = 0; y < kIconSize; ++y) {
    for (int byte = 0; byte < 4; ++byte) {
      uint8_t bits = 0;
      for (int x = byte * 8; x < byte * 8 + 8; ++x) {
        const int row = kIconSize - 1 - x;
        bits = static_cast<uint8_t>((bits << 1) | ((packed[row * 4 + y / 8] >> (7 - y % 8)) & 1));
      }
      out[y * 4 + byte] = bits;
    }
  }
}

}  // namespace apps
