// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "RecentBooksStore.h"
#include "activities/ActivityManager.h"
#include "apps/AppRegistry.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;
class MappedInputManager;

// Home's two screens (TTL layer). Screen 1 "Reading": the current book (drawn by the theme), the News and Blog
// boxes (HomeWidgets), then the reading numbers. Screen 2 "Menu": rows of icon + text. A long press of the front
// Left/Right keys switches screens; two dots show which one is open. Selection runs top to bottom.
// HomeActivity only calls begin / handle / draw / openBox.
namespace apps {

enum class HomePage : uint8_t { Reading, Menu, Rack };  // Rack: UI mock only

// The four big numbers on screen 1, from the engine's day counters (days.bin); dashes while the clock is unknown.
struct HomeStats {
  bool known = false;
  uint32_t minutesToday = 0;
  uint32_t streakDays = 0;
  uint32_t pagesWeek = 0;
  uint32_t articlesWeek = 0;
};

// What a key press asks Home to do.
struct HomeAction {
  bool redraw = false;
  bool openBook = false;                   // the book card (or Back with an open book)
  HomeMenuItem open = HomeMenuItem::NONE;  // a box or row was activated
};

inline constexpr size_t kMaxTiles = 7;  // Browse, Library, [Plugins], File transfer, Teeny Tiny Library, Apps, Settings
inline constexpr unsigned long kSwitchHoldMs = 700;

class HomeScreens {
 public:
  // books: Home's opened books (books only, newest first). With none, a random library book is added at the
  // front and the card shows a Random tag. initial: the item Home was left from (its screen and row).
  void begin(GfxRenderer& renderer, std::vector<RecentBook>& books, bool plugins, HomeMenuItem initial);
  HomeAction handle(const MappedInputManager& input);
  // Everything below the theme's header; the current-book card is the theme's (drawn when bookCardShown()).
  void draw(const GfxRenderer& renderer, const Rect& content) const;
  // Opens a News / Blog box; false when the item is not one.
  bool openBox(HomeMenuItem item, ActivityManager& manager) const;
  bool bookCardShown() const { return page_ == HomePage::Reading; }
  bool bookFocused() const { return page_ == HomePage::Reading && cardIsItem() && focus_ == 0; }

 private:
  struct Tile {
    HomeMenuItem item;
    const char* label;
    const uint8_t* icon;
  };
  int count() const;
  bool cardIsItem() const { return hasBook_ || randomBook_; }
  int widgetBase() const { return cardIsItem() ? 1 : 0; }
  HomeMenuItem itemAt(int focus) const;
  void land(HomeMenuItem initial);

  HomeRows rows_;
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
