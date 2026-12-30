// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <vector>

#include "RecentBooksStore.h"
#include "activities/ActivityManager.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;
class MappedInputManager;

// TTL 0.20.0 single Home screen (TTL layer): the Continue Reading card on top, then the seven entries
// News, Blogs, Magazine, Library, Browse Files, Settings, Teeny Tiny Library. Button boards (X4) show them as
// rows with circular top-to-bottom navigation; touch boards (X4 Pro) show equal square buttons in a 3 + 3 + 1 grid.
namespace apps {

// What a key press or tap asks Home to do.
struct HomeAction {
  bool redraw = false;
  bool openBook = false;                   // the Continue Reading card
  bool openSource = false;                 // unused since 0.20.0 (kept for HomeActivity)
  HomeMenuItem open = HomeMenuItem::NONE;  // an entry was activated
};

// Continue Reading cover thumbnail height (0.20.3): generated once at this size and drawn 1:1, like CrossPoint.
inline constexpr int kHomeCoverThumbH = 188;  // 0.20.4: bigger cover, card without its border

class HomeScreens {
 public:
  HomeScreens() = default;
  ~HomeScreens() = default;
  HomeScreens(const HomeScreens&) = delete;
  HomeScreens& operator=(const HomeScreens&) = delete;

  // books: Home's opened books (books only, newest first). With none, a random library book is added at the
  // front and the card shows a Random tag. initial: the item Home was left from (its row gets the focus).
  void begin(GfxRenderer& renderer, std::vector<RecentBook>& books, bool plugins, HomeMenuItem initial);
  HomeAction handle(const MappedInputManager& input);
  // Draw-time font guard (caller holds RenderLock): restores Tamil UI fallback if dropped.
  void ensureFonts(GfxRenderer& renderer);
  // Everything below the status bar, including the Continue Reading card.
  void draw(const GfxRenderer& renderer, const Rect& content) const;
  bool openBox(HomeMenuItem item, ActivityManager& manager) const;
  void openSource(ActivityManager& manager);
  bool bookCardShown() const { return true; }
  bool bookFocused() const { return cardShown_ && focus_ == 0; }
  // Progress of the card's book (0-100), or -1 when unknown.
  void setProgress(int progress) { progress_ = progress; }

 private:
  bool handleTouch(const MappedInputManager& input, HomeAction& action);
  void land(HomeMenuItem initial);
  HomeMenuItem entryItem(int entry) const;
  void activate(HomeAction& action) const;

  int focus_ = 0;
  bool cardShown_ = false;
  bool randomBook_ = false;
  bool needsTamil_ = false;
  bool tamilGuardTried_ = false;
  int progress_ = -1;
  GfxRenderer* renderer_ = nullptr;
  std::vector<RecentBook>* books_ = nullptr;
  uint8_t iconBuf_[3][128] = {};
  const uint8_t* appIcons_[3] = {nullptr, nullptr, nullptr};
};

int stepFocus(int focus, int count, int dir);

}  // namespace apps
