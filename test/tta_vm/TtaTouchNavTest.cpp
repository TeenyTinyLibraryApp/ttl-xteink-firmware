#include <gtest/gtest.h>

#include <vector>

#include "tta/TtaRows.h"
#include "tta/TtaTouchNav.h"

namespace {

using tta::Gesture;
using tta::HitKind;
using tta::Surface;

TEST(TtaTouchNav, RowsTapFocusesAndConfirms) {
  const auto step = tta::touchStep(Gesture::Tap, Surface::Rows, HitKind::Row, 3);
  EXPECT_EQ(step.rowsFocus, 3);
  EXPECT_EQ(step.seekRow, -1);
  EXPECT_EQ(step.button, tta::kTouchConfirm);
  EXPECT_EQ(step.kind, tta::kTouchPress);
}

TEST(TtaTouchNav, DownOnlyHighlights) {
  const auto rows = tta::touchStep(Gesture::Down, Surface::Rows, HitKind::Row, 2);
  EXPECT_EQ(rows.rowsFocus, 2);
  EXPECT_EQ(rows.button, tta::kTouchNone);
  const auto list = tta::touchStep(Gesture::Down, Surface::List, HitKind::Row, 5);
  EXPECT_EQ(list.seekRow, 5);
  EXPECT_EQ(list.button, tta::kTouchNone);
}

TEST(TtaTouchNav, HoldIsALongConfirm) {
  const auto step = tta::touchStep(Gesture::Hold, Surface::Rows, HitKind::Row, 1);
  EXPECT_EQ(step.button, tta::kTouchConfirm);
  EXPECT_EQ(step.kind, tta::kTouchLong);
}

TEST(TtaTouchNav, ListTapSeeksThenOpens) {
  const auto step = tta::touchStep(Gesture::Tap, Surface::List, HitKind::Row, 4);
  EXPECT_EQ(step.seekRow, 4);
  EXPECT_EQ(step.rowsFocus, -1);
  EXPECT_EQ(step.button, tta::kTouchConfirm);
}

TEST(TtaTouchNav, TabTapSwitchesSourceWithoutOpening) {
  const auto tap = tta::touchStep(Gesture::Tap, Surface::List, HitKind::Tab, 2);
  EXPECT_EQ(tap.seekTab, 2);
  EXPECT_EQ(tap.button, tta::kTouchNone);
  // A resting finger on a tab does nothing until it lifts.
  EXPECT_EQ(tta::touchStep(Gesture::Down, Surface::List, HitKind::Tab, 2).seekTab, -1);
}

TEST(TtaTouchNav, Swipes) {
  EXPECT_EQ(tta::touchStep(Gesture::SwipeLeft, Surface::List, HitKind::None, -1).button, tta::kTouchRight);
  EXPECT_EQ(tta::touchStep(Gesture::SwipeRight, Surface::List, HitKind::None, -1).button, tta::kTouchLeft);
  const auto up = tta::touchStep(Gesture::SwipeUp, Surface::List, HitKind::None, -1);
  EXPECT_EQ(up.button, tta::kTouchDown);
  EXPECT_EQ(up.kind, tta::kTouchLong);  // a page
  const auto rowsDown = tta::touchStep(Gesture::SwipeDown, Surface::Rows, HitKind::None, -1);
  EXPECT_EQ(rowsDown.button, tta::kTouchUp);
  EXPECT_EQ(rowsDown.kind, tta::kTouchPress);  // one row
  // Rows view: sideways swipes mean nothing.
  EXPECT_EQ(tta::touchStep(Gesture::SwipeLeft, Surface::Rows, HitKind::None, -1).button, tta::kTouchNone);
}

TEST(TtaTouchNav, MissesAndUnknownSurfacesDoNothing) {
  const auto miss = tta::touchStep(Gesture::Tap, Surface::List, HitKind::None, -1);
  EXPECT_EQ(miss.button, tta::kTouchNone);
  EXPECT_EQ(miss.seekRow, -1);
  EXPECT_EQ(tta::touchStep(Gesture::Tap, Surface::None, HitKind::Row, 1).button, tta::kTouchNone);
  EXPECT_EQ(tta::touchStep(Gesture::None, Surface::Rows, HitKind::Row, 1).rowsFocus, -1);
}

TEST(TtaTouchNav, SeekButtonDirection) {
  EXPECT_EQ(tta::seekButton(2, 2, false), tta::kTouchNone);
  EXPECT_EQ(tta::seekButton(2, 5, false), tta::kTouchDown);
  EXPECT_EQ(tta::seekButton(5, 2, false), tta::kTouchUp);
  EXPECT_EQ(tta::seekButton(0, 3, true), tta::kTouchRight);
  EXPECT_EQ(tta::seekButton(3, 0, true), tta::kTouchLeft);
}

TEST(TtaTouchNav, SeekStepsTheAppCursorToTheRow) {
  int row = 1;
  std::vector<int32_t> pressed;
  const bool reached = tta::seekTo(
      4, false, [&] { return row; },
      [&](const int32_t b) {
        pressed.push_back(b);
        row += b == tta::kTouchDown ? 1 : -1;
        return true;
      });
  EXPECT_TRUE(reached);
  EXPECT_EQ(row, 4);
  EXPECT_EQ(pressed, (std::vector<int32_t>{tta::kTouchDown, tta::kTouchDown, tta::kTouchDown}));
}

TEST(TtaTouchNav, SeekTabPagesThroughToTheSource) {
  // Two pages per source: a Right long-step pages first, then moves to the next source.
  int source = 0;
  int page = 0;
  const bool reached = tta::seekTo(
      2, true, [&] { return source; },
      [&](const int32_t b) {
        EXPECT_EQ(b, tta::kTouchRight);
        if (++page == 2) {
          page = 0;
          ++source;
        }
        return true;
      });
  EXPECT_TRUE(reached);
  EXPECT_EQ(source, 2);
}

TEST(TtaTouchNav, SeekStopsWhenTheAppIgnoresOrStops) {
  int presses = 0;
  EXPECT_FALSE(tta::seekTo(
      3, false, [] { return 0; },
      [&](int32_t) {
        ++presses;
        return true;
      }));
  EXPECT_EQ(presses, 1);  // the cursor did not move: no endless pressing
  EXPECT_FALSE(tta::seekTo(3, false, [] { return 0; }, [](int32_t) { return false; }));
  int tabPresses = 0;
  EXPECT_FALSE(tta::seekTo(
      3, true, [] { return 0; },
      [&](int32_t) {
        ++tabPresses;
        return true;
      },
      8));
  EXPECT_EQ(tabPresses, 8);  // capped
}

TEST(TtaTouchNav, RowsFocusAtSkipsTextRows) {
  tta::Rows rows;
  rows.add(tta::kRowHeader, 0, 0, "Head", 4);
  rows.add(tta::kRowText, 0, 0, "A", 1);
  rows.add(tta::kRowCheck, 0, 0, "B", 1);
  EXPECT_EQ(rows.focus(), 2);
  EXPECT_FALSE(rows.focusAt(0));
  EXPECT_FALSE(rows.focusAt(7));
  EXPECT_EQ(rows.focus(), 2);
  rows.add(tta::kRowCounter, 1, 5, "C", 1);
  EXPECT_TRUE(rows.focusAt(3));
  EXPECT_EQ(rows.focus(), 3);
}

}  // namespace
