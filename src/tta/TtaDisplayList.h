// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

// Teeny Tiny Apps draw calls are recorded here, not drawn: the app runs on the main loop and
// the render task (or a web simulator, or a Home widget cache) replays the list. Fixed size, no heap.
namespace tta {

// View = the firmware list (host API v2), Rows = the rows view (v3): drawn between the header and the hints.
enum class DrawOp : uint8_t { Header, Text, BigText, Hints, View, Rows };

struct DrawItem {
  DrawOp op;
  int16_t x;
  int16_t y;
  uint16_t offset;
  uint16_t length;
};

class DisplayList {
 public:
  static constexpr size_t kMaxItems = 16;
  static constexpr size_t kTextBytes = 256;

  void clear() {
    count_ = 0;
    used_ = 0;
  }

  // False (and nothing recorded) when the item or text buffer is full.
  bool add(const DrawOp op, const int32_t x, const int32_t y, const char* text, const size_t length) {
    if (count_ >= kMaxItems || length > kTextBytes - used_) return false;
    if (length != 0) std::memcpy(text_.data() + used_, text, length);
    items_[count_++] = DrawItem{op, clamp16(x), clamp16(y), used_, static_cast<uint16_t>(length)};
    used_ = static_cast<uint16_t>(used_ + length);
    return true;
  }

  size_t size() const { return count_; }
  const DrawItem& operator[](const size_t index) const { return items_[index]; }
  std::string_view text(const DrawItem& item) const { return {text_.data() + item.offset, item.length}; }

 private:
  static int16_t clamp16(const int32_t value) {
    return static_cast<int16_t>(std::clamp<int32_t>(value, -32768, 32767));
  }

  std::array<DrawItem, kMaxItems> items_{};
  std::array<char, kTextBytes> text_{};
  uint8_t count_ = 0;
  uint16_t used_ = 0;
};

}  // namespace tta
