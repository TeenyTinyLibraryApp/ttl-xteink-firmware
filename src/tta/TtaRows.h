// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

// Host API v3 rows view (pure, host-tested): a firmware-drawn list of text, checklist, counter and
// progress rows. The app adds rows and flips values; the firmware owns the text, the focus and
// the drawing (the same menu rows as the Apps screen). Fixed size, allocated only while an app
// uses it.
namespace tta {

enum RowType : int32_t { kRowText, kRowCheck, kRowCounter, kRowProgress, kRowHeader, kRowTypeCount };

class Rows {
 public:
  static constexpr size_t kMaxRows = 24;
  static constexpr size_t kTextBytes = 1024;

  void clear() {
    count_ = 0;
    used_ = 0;
    focus_ = -1;
  }

  // Index of the new row, or -1 (bad type, full, text over 48 bytes).
  int32_t add(const int32_t type, const int32_t a, const int32_t b, const char* text, const size_t length) {
    if (type < 0 || type >= kRowTypeCount || count_ >= kMaxRows || length > 48 || length > kTextBytes - used_)
      return -1;
    if (length != 0) std::memcpy(text_.data() + used_, text, length);
    rows_[count_] = Row{static_cast<uint8_t>(type), clamp16(a), clamp16(b), used_, static_cast<uint8_t>(length)};
    used_ = static_cast<uint16_t>(used_ + length);
    if (focus_ < 0 && selectable(count_)) focus_ = static_cast<int8_t>(count_);
    return count_++;
  }

  bool set(const int32_t index, const int32_t a, const int32_t b) {
    if (index < 0 || index >= count_) return false;
    rows_[index].a = clamp16(a);
    rows_[index].b = clamp16(b);
    return true;
  }

  // Next selectable row in `direction` (-1 / +1), wrapping; no change when there is none.
  void move(const int32_t direction) {
    if (focus_ < 0 || count_ == 0) return;
    for (uint8_t step = 1; step <= count_; ++step) {
      const int candidate = (focus_ + (direction < 0 ? count_ - step : step)) % count_;
      if (selectable(static_cast<uint8_t>(candidate))) {
        focus_ = static_cast<int8_t>(candidate);
        return;
      }
    }
  }

  // Touch: focus a selectable row directly; false (no change) for a text/header row or out of range.
  bool focusAt(const int32_t index) {
    if (index < 0 || index >= count_ || !selectable(static_cast<uint8_t>(index))) return false;
    focus_ = static_cast<int8_t>(index);
    return true;
  }

  int32_t focus() const { return focus_; }
  int32_t size() const { return count_; }
  int32_t type(const int32_t index) const { return index >= 0 && index < count_ ? rows_[index].type : -1; }

  // What the menu row shows: "[x] Walk", "Pages  12/20", "Pages  [#####-----] 12/20".
  std::string label(const int32_t index) const {
    if (index < 0 || index >= count_) return {};
    const Row& row = rows_[index];
    std::string text(text_.data() + row.offset, row.length);
    switch (row.type) {
      case kRowCheck:
        return (row.a ? "[x] " : "[ ] ") + text;
      case kRowCounter:
        return text + "  " + std::to_string(row.a) + (row.b > 0 ? "/" + std::to_string(row.b) : "");
      case kRowProgress: {
        const int cells = row.b > 0 ? std::clamp(row.a * 10 / row.b, 0, 10) : 0;
        return text + "  [" + std::string(cells, '#') + std::string(10 - cells, '-') + "] " + std::to_string(row.a) +
               "/" + std::to_string(row.b);
      }
      default:
        return text;
    }
  }

 private:
  struct Row {
    uint8_t type;
    int16_t a;
    int16_t b;
    uint16_t offset;
    uint8_t length;
  };

  bool selectable(const uint8_t index) const {
    return rows_[index].type != kRowText && rows_[index].type != kRowHeader;
  }
  static int16_t clamp16(const int32_t value) {
    return static_cast<int16_t>(std::clamp<int32_t>(value, -32768, 32767));
  }

  std::array<Row, kMaxRows> rows_{};
  std::array<char, kTextBytes> text_{};
  uint8_t count_ = 0;
  uint16_t used_ = 0;
  int8_t focus_ = -1;
};

}  // namespace tta
