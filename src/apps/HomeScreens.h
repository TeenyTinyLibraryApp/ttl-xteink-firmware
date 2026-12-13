// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <cstdint>

#include "activities/ActivityManager.h"
#include "apps/AppRegistry.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;
class MappedInputManager;

// Home's two screens (TTL layer). Screen 1 "Reading": the current book (drawn by the theme), the News and Blog
// boxes (HomeWidgets), then the reading numbers. Screen 2 "Menu": a grid of boxed-icon tiles. A long press of the
// front Left/Right keys switches screens; two dots show which one is open. Selection runs in the order the screen
// is read, top to bottom, left to right. HomeActivity only calls begin / handle / draw.
namespace apps {

enum class HomePage : uint8_t { Reading, Menu };

// The four big numbers on screen 1. MOCK values until the engine's day counters (tta/engine, days.bin) are read.
struct HomeStats {
  uint16_t minutesToday = 0;
  uint16_t streakDays = 0;
  uint16_t pagesWeek = 0;
  uint16_t articlesWeek = 0;
};

// What a key press asks Home to do.
struct HomeAction {
  bool redraw = false;
  bool openBook = false;                   // the current-book card was activated
  HomeMenuItem open = HomeMenuItem::NONE;  // a box or tile was activated
};

inline constexpr size_t kMaxTiles = 7;  // Browse, Library, [Plugins], File transfer, Teeny Tiny Library, Apps, Settings
inline constexpr unsigned long kSwitchHoldMs = 700;

class HomeScreens {
 public:
  // `initial`: the item Home was left from (its screen and tile), NONE for the first open.
  // randomBook: no book was opened, so the card shows a random library book with a Random tag.
  void begin(bool hasBook, bool randomBook, const HomeRows* rows, bool plugins, HomeMenuItem initial);
  HomeAction handle(MappedInputManager& input);
  // Everything below the theme's header; the current-book card is the theme's (drawn when bookCardShown()).
  void draw(const GfxRenderer& renderer, const Rect& content) const;
  HomePage page() const { return page_; }
  bool bookCardShown() const { return page_ == HomePage::Reading; }
  bool bookFocused() const { return page_ == HomePage::Reading && cardIsItem() && focus_ == 0; }
  bool randomTag() const { return randomBook_; }

 private:
  struct Tile {
    HomeMenuItem item;
    const char* label;
    const uint8_t* icon;
  };
  int count() const;
  bool cardIsItem() const { return hasBook_ || randomBook_; }
  int widgetBase() const { return cardIsItem() ? 1 : 0; }
  void switchTo(HomePage page);
  HomeMenuItem itemAt(int focus) const;

  const HomeRows* rows_ = nullptr;
  std::array<Tile, kMaxTiles> tiles_{};
  uint8_t tileCount_ = 0;
  HomePage page_ = HomePage::Reading;
  uint8_t focus_ = 0;
  bool hasBook_ = false;
  bool randomBook_ = false;
  bool ttlDot_ = false;
  bool appsDot_ = false;
  HomeStats stats_;
};

// Screen choice and selection step: pure, host-tested.
HomePage pageAfterHold(HomePage page, bool right);
int stepFocus(int focus, int count, int dir);

}  // namespace apps
