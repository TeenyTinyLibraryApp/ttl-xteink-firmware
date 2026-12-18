// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>

// Touch for every Teeny Tiny App, without rebuilding one (pure, host-tested). A gesture on the
// firmware-drawn surfaces (rows view, article list) becomes the buttons the app already handles
// (ttl.h TTL_BTN_*), so the app keeps its own cursor and state exactly as with the keys:
//   rows view : touch down = highlight the row; tap = focus + Confirm; hold = focus + long Confirm;
//               swipe up / down = next / previous row.
//   list view : touch down = step the cursor to the row; tap = step there + Confirm; tap a source
//               tab = long-step to that source; swipe left / right = page forward / back;
//               swipe up / down = a page down / up.
// Back (header back button, left-edge swipe) and Home stay with MappedInputManager.
namespace tta {

// ttl.h TTL_BTN_* / TTL_PRESS, TTL_LONG.
enum TouchButton : int32_t {
  kTouchNone = 0,
  kTouchConfirm = 1,
  kTouchLeft = 2,
  kTouchRight = 3,
  kTouchUp = 4,
  kTouchDown = 5
};
enum TouchKind : int32_t { kTouchPress = 0, kTouchLong = 1 };

enum class Gesture : uint8_t { None, Down, Tap, Hold, SwipeLeft, SwipeRight, SwipeUp, SwipeDown };
enum class Surface : uint8_t { None, Rows, List };  // what the app shows
enum class HitKind : uint8_t { None, Row, Tab };    // what is under the finger

struct TouchStep {
  int32_t button = kTouchNone;  // sent after any focus / seek; none = only a highlight change
  int32_t kind = kTouchPress;
  int16_t rowsFocus = -1;  // rows view: focus this row first (the firmware owns that focus)
  int16_t seekRow = -1;    // list view: step the cursor to this row first
  int16_t seekTab = -1;    // list view: long-step to this source first
};

inline TouchStep touchStep(const Gesture gesture, const Surface surface, const HitKind hit, const int index) {
  TouchStep step;
  const bool row = hit == HitKind::Row && index >= 0;
  const auto idx = static_cast<int16_t>(index);
  switch (gesture) {
    case Gesture::SwipeUp:
      step.button = kTouchDown;
      step.kind = surface == Surface::List ? kTouchLong : kTouchPress;
      return step;
    case Gesture::SwipeDown:
      step.button = kTouchUp;
      step.kind = surface == Surface::List ? kTouchLong : kTouchPress;
      return step;
    case Gesture::SwipeLeft:
    case Gesture::SwipeRight:
      if (surface == Surface::List) step.button = gesture == Gesture::SwipeLeft ? kTouchRight : kTouchLeft;
      return step;
    case Gesture::Down:
    case Gesture::Tap:
    case Gesture::Hold:
      break;
    default:
      return step;
  }
  if (surface == Surface::List && hit == HitKind::Tab && index >= 0) {
    if (gesture == Gesture::Tap) step.seekTab = idx;
    return step;
  }
  if (!row || surface == Surface::None) return step;
  (surface == Surface::Rows ? step.rowsFocus : step.seekRow) = idx;
  if (gesture != Gesture::Down) {
    step.button = kTouchConfirm;
    step.kind = gesture == Gesture::Hold ? kTouchLong : kTouchPress;
  }
  return step;
}

// The button that moves the list cursor from current toward target: Up / Down within a page
// (rows), Left / Right through pages and sources (tabs). kTouchNone when already there.
inline int32_t seekButton(const int current, const int target, const bool tab) {
  if (current == target) return kTouchNone;
  if (tab) return target > current ? kTouchRight : kTouchLeft;
  return target > current ? kTouchDown : kTouchUp;
}

// Presses toward target until pos() reaches it, a press does not move the cursor, or cap presses.
// press(button) returns false when the app stopped. Returns whether the target was reached.
template <typename Pos, typename Press>
bool seekTo(const int target, const bool tab, Pos pos, Press press, const int cap = 64) {
  for (int i = 0; i < cap; ++i) {
    const int before = pos();
    const int32_t button = seekButton(before, target, tab);
    if (button == kTouchNone) return true;
    if (!press(button)) return false;
    if (pos() == before && !tab) return false;  // the app does not step this list; stop
  }
  return pos() == target;
}

}  // namespace tta
