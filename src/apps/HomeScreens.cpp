// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/HomeScreens.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <cstdio>
#include <string>

#include "MappedInputManager.h"
#include "apps/AppIcon.h"
#include "apps/HomeWidgets.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlSystemFiles.h"

namespace apps {
namespace {

constexpr int kSection = 12;  // between the book card, the boxes and the numbers
constexpr int kTileGap = 8;   // between tiles
constexpr int kRadius = 8;
constexpr int kDot = 8;
constexpr int kDotGap = 10;
constexpr int kDotsZone = 28;  // above the button hints
constexpr int kBigFont = NOTOSANS_18_FONT_ID;
constexpr int kTileScale = 2;                          // the 32 px icon drawn at 64 px
constexpr int kTileBox = kIconSize * kTileScale + 20;  // same square box on every tile

int hintsTop(const GfxRenderer& renderer) {
  return renderer.getScreenHeight() - UITheme::getInstance().getMetrics().buttonHintsHeight;
}

void drawDots(const GfxRenderer& renderer, const HomePage page) {
  const int total = 2 * kDot + kDotGap;
  int x = (renderer.getScreenWidth() - total) / 2;
  const int y = hintsTop(renderer) - kDotsZone / 2 - kDot / 2;
  for (int i = 0; i < 2; ++i, x += kDot + kDotGap) {
    if (i == static_cast<int>(page)) {
      renderer.fillRoundedRect(x, y, kDot, kDot, kDot / 2, Color::Black);
    } else {
      renderer.drawRoundedRect(x, y, kDot, kDot, 1, kDot / 2, true);
    }
  }
}

// Light dotted line (every other pixel), horizontal or vertical.
void dottedLine(const GfxRenderer& renderer, const int x, const int y, const int length, const bool horizontal) {
  for (int i = 0; i < length; i += 2) renderer.drawPixel(x + (horizontal ? i : 0), y + (horizontal ? 0 : i), true);
}

void drawStat(const GfxRenderer& renderer, const Rect& cell, const unsigned value, const char* label) {
  char text[8];
  std::snprintf(text, sizeof(text), "%u", value);
  const int numberH = renderer.getLineHeight(kBigFont);
  const int labelH = renderer.getLineHeight(SMALL_FONT_ID);
  int y = cell.y + (cell.height - numberH - labelH) / 2;
  renderer.drawText(kBigFont, cell.x + (cell.width - renderer.getTextWidth(kBigFont, text, EpdFontFamily::BOLD)) / 2, y,
                    text, true, EpdFontFamily::BOLD);
  y += numberH;
  renderer.drawText(SMALL_FONT_ID, cell.x + (cell.width - renderer.getTextWidth(SMALL_FONT_ID, label)) / 2, y, label,
                    true);
}

// A thin box split in four by light dotted lines; the numbers sit in the middle of each quarter.
void drawStats(const GfxRenderer& renderer, const Rect& box, const HomeStats& stats) {
  renderer.drawRoundedRect(box.x, box.y, box.width, box.height, 1, kRadius, true);
  const int halfW = box.width / 2;
  const int halfH = box.height / 2;
  dottedLine(renderer, box.x + halfW, box.y + kRadius, box.height - 2 * kRadius, false);
  dottedLine(renderer, box.x + kRadius, box.y + halfH, box.width - 2 * kRadius, true);
  drawStat(renderer, Rect{box.x, box.y, halfW, halfH}, stats.minutesToday, "min today");
  drawStat(renderer, Rect{box.x + halfW, box.y, halfW, halfH}, stats.streakDays, "day streak");
  drawStat(renderer, Rect{box.x, box.y + halfH, halfW, box.height - halfH}, stats.pagesWeek, "pages, 7 days");
  drawStat(renderer, Rect{box.x + halfW, box.y + halfH, halfW, box.height - halfH}, stats.articlesWeek,
           "articles, 7 days");
}

void drawTile(const GfxRenderer& renderer, const Rect& rect, const char* label, const uint8_t* icon, const bool dot,
              const bool focused) {
  if (focused) renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, kRadius, Color::LightGray);
  renderer.drawRoundedRect(rect.x, rect.y, rect.width, rect.height, 1, kRadius, true);
  const int labelH = renderer.getLineHeight(UI_10_FONT_ID);
  constexpr int kGapIconLabel = 16;
  const int groupH = kTileBox + kGapIconLabel + labelH;
  const int top = rect.y + (rect.height - groupH) / 2;
  const int iconX = rect.x + (rect.width - kTileBox) / 2;
  renderer.drawRoundedRect(iconX, top, kTileBox, kTileBox, 3, 12, true);
  if (icon)
    drawIconBits(renderer, iconX + (kTileBox - kIconSize * kTileScale) / 2,
                 top + (kTileBox - kIconSize * kTileScale) / 2, icon, kTileScale);
  if (dot) renderer.fillRect(iconX + kTileBox - 6, top - 2, 10, 10, true);
  const std::string text = renderer.truncatedText(UI_10_FONT_ID, label, rect.width - 16);
  renderer.drawText(UI_10_FONT_ID, rect.x + (rect.width - renderer.getTextWidth(UI_10_FONT_ID, text.c_str())) / 2,
                    top + kTileBox + kGapIconLabel, text.c_str(), true);
}

}  // namespace

HomePage pageAfterHold(const HomePage page, const bool right) {
  if (right) return HomePage::Menu;
  (void)page;
  return HomePage::Reading;
}

int stepFocus(const int focus, const int count, const int dir) {
  if (count <= 0) return 0;
  return (focus + count + dir) % count;
}

void HomeScreens::begin(const bool hasBook, const HomeRows* rows, const bool plugins, const HomeMenuItem initial) {
  hasBook_ = hasBook;
  rows_ = rows;
  tileCount_ = 0;
  const auto add = [this](const HomeMenuItem item, const char* label, const uint8_t* icon) {
    tiles_[tileCount_++] = Tile{item, label, icon};
  };
  add(HomeMenuItem::FILE_BROWSER, tr(STR_BROWSE_FILES), builtinIcon("Folder"));
  add(HomeMenuItem::LIBRARY, tr(STR_LIBRARY), builtinIcon("Library"));
  if (plugins) add(HomeMenuItem::PLUGINS, tr(STR_PLUGINS), builtinIcon("Blocks"));
  add(HomeMenuItem::FILE_TRANSFER, tr(STR_FILE_TRANSFER), builtinIcon("Wifi"));
  add(HomeMenuItem::TTL, "Teeny Tiny Library", kTtlIcon);
  add(HomeMenuItem::APP_1, "Apps", builtinIcon("Blocks"));  // APP_1 = the Apps tile (the dock items are retired)
  add(HomeMenuItem::SETTINGS_MENU, tr(STR_SETTINGS_TITLE), builtinIcon("Settings"));
  ttlDot_ = ttl::ttlHasPendingUpdate('F');
  appsDot_ = ttl::ttlHasPendingUpdate('A');
  // MOCK numbers (clearly placeholders): the real ones come from the engine's day counters.
  stats_ = HomeStats{42, 5, 318, 12};

  page_ = count() > 0 ? HomePage::Reading : HomePage::Menu;
  focus_ = 0;
  if (initial == HomeMenuItem::NONE) return;
  if (initial == HomeMenuItem::WIDGET_1 || initial == HomeMenuItem::WIDGET_2) {
    page_ = HomePage::Reading;
    focus_ = static_cast<uint8_t>(widgetBase() + (initial == HomeMenuItem::WIDGET_2 ? 1 : 0));
    if (focus_ >= count()) focus_ = 0;
    return;
  }
  // Any retired dock item (an app's icon) lands on the Apps tile.
  const bool dockItem = static_cast<int>(initial) >= static_cast<int>(HomeMenuItem::APP_1) &&
                        static_cast<int>(initial) <= static_cast<int>(HomeMenuItem::APP_6);
  for (uint8_t i = 0; i < tileCount_; ++i) {
    if (tiles_[i].item == (dockItem ? HomeMenuItem::APP_1 : initial)) {
      page_ = HomePage::Menu;
      focus_ = i;
      return;
    }
  }
}

int HomeScreens::count() const {
  if (page_ == HomePage::Menu) return tileCount_;
  return widgetBase() + (rows_ ? rows_->widgets : 0);
}

void HomeScreens::switchTo(const HomePage page) {
  page_ = page;
  focus_ = 0;
}

HomeMenuItem HomeScreens::itemAt(const int focus) const {
  if (page_ == HomePage::Menu) return focus < tileCount_ ? tiles_[focus].item : HomeMenuItem::NONE;
  const int widget = focus - widgetBase();
  return widget >= 0 && rows_ && widget < rows_->widgets ? rows_->rows[widget].item : HomeMenuItem::NONE;
}

HomeAction HomeScreens::handle(MappedInputManager& input) {
  using Button = MappedInputManager::Button;
  HomeAction action;
  // A long press of the front Left/Right keys switches screens; the release after it is swallowed by the manager,
  // so the selection moves on release (a short press) and never on the press that starts a hold.
  const bool holdRight = input.wasLongPressed(Button::Right, kSwitchHoldMs);
  const bool holdLeft = !holdRight && input.wasLongPressed(Button::Left, kSwitchHoldMs);
  if (holdRight || holdLeft) {
    const HomePage target = pageAfterHold(page_, holdRight);
    if (target != page_) {
      switchTo(target);
      action.redraw = true;
    }
    return action;
  }
  const auto swipe = input.wasSwipe();
  const int dir =
      input.wasReleased(Button::NavNext) || swipe == MappedInputManager::SwipeDir::Up
          ? 1
          : (input.wasReleased(Button::NavPrevious) || swipe == MappedInputManager::SwipeDir::Down ? -1 : 0);
  if (dir != 0) {
    focus_ = static_cast<uint8_t>(stepFocus(focus_, count(), dir));
    action.redraw = true;
    return action;
  }
  if (input.wasReleased(Button::Back) && hasBook_) {
    action.openBook = true;  // Back resumes the book, as before
  } else if (input.wasReleased(Button::Confirm) && count() > 0) {
    if (bookFocused()) {
      action.openBook = true;
    } else {
      action.open = itemAt(focus_);
    }
  }
  return action;
}

void HomeScreens::draw(const GfxRenderer& renderer, const Rect& content) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int x = content.x + metrics.contentSidePadding;  // the book card's own edges
  const int width = content.width - 2 * metrics.contentSidePadding;
  const int limit = hintsTop(renderer) - kDotsZone;
  int y = metrics.homeTopPadding;
  if (page_ == HomePage::Reading) {
    y += metrics.homeCoverTileHeight + kSection;
    if (rows_ && rows_->widgets > 0) {
      const int firstWidget = widgetBase();
      drawWidgets(renderer, Rect{x, y, width, 0}, *rows_, focus_ - firstWidget);
      y += widgetsHeight(renderer, *rows_) + kSection;
    }
    drawStats(renderer, Rect{x, y, width, limit - y}, stats_);
  } else {
    const int rowsN = (tileCount_ + 1) / 2;
    const int tileW = (width - kTileGap) / 2;
    const int tileH = (limit - y - (rowsN - 1) * kTileGap) / rowsN;
    for (int i = 0; i < tileCount_; ++i) {
      const Tile& tile = tiles_[i];
      const bool dot = (tile.item == HomeMenuItem::TTL && ttlDot_) || (tile.item == HomeMenuItem::APP_1 && appsDot_);
      drawTile(renderer, Rect{x + (i % 2) * (tileW + kTileGap), y + (i / 2) * (tileH + kTileGap), tileW, tileH},
               tile.label, tile.icon, dot, i == focus_);
    }
  }
  drawDots(renderer, page_);
}

}  // namespace apps
