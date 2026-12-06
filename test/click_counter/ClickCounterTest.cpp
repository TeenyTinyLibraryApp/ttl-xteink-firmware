#include <gtest/gtest.h>

#include "apps/ClickCounter.h"
#include "util/ListWindow.h"

TEST(ClickCounter, CountsUpByOne) {
  EXPECT_EQ(apps::nextClickCount(0), 1u);
  EXPECT_EQ(apps::nextClickCount(41), 42u);
}

TEST(ClickCounter, WrapsToZeroAfterTheCap) {
  EXPECT_EQ(apps::nextClickCount(apps::kClickMaxCount - 1), apps::kClickMaxCount);
  EXPECT_EQ(apps::nextClickCount(apps::kClickMaxCount), 0u);
}

TEST(ClickCounter, StoredValueAboveCapStartsFresh) {
  EXPECT_EQ(apps::sanitizeClickCount(0), 0u);
  EXPECT_EQ(apps::sanitizeClickCount(apps::kClickMaxCount), apps::kClickMaxCount);
  EXPECT_EQ(apps::sanitizeClickCount(apps::kClickMaxCount + 1), 0u);
  EXPECT_EQ(apps::sanitizeClickCount(0xFFFFFFFFu), 0u);
}

TEST(ListWindow, ListThatFitsIsNeverShifted) {
  for (int selected = -1; selected < 6; ++selected) EXPECT_EQ(listWindowFirst(selected, 6, 6), 0);
  EXPECT_EQ(listWindowFirst(2, 4, 6), 0);
}

TEST(ListWindow, MovesOnlyWhenSelectionFallsOffTheBottom) {
  // Home on X4: 7 rows, 6 fit.
  for (int selected = 0; selected < 6; ++selected) EXPECT_EQ(listWindowFirst(selected, 7, 6), 0);
  EXPECT_EQ(listWindowFirst(6, 7, 6), 1);
}

TEST(ListWindow, StaysInRangeForAnySelection) {
  EXPECT_EQ(listWindowFirst(-3, 9, 4), 0);
  EXPECT_EQ(listWindowFirst(100, 9, 4), 5);
  EXPECT_EQ(listWindowFirst(5, 9, 0), 0);
}
