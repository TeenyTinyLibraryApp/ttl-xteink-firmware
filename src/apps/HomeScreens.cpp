// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/HomeScreens.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Memory.h>
#include <esp_random.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "CrossPointSettings.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "activities/RenderLock.h"
#include "apps/AppIcon.h"
#include "apps/FeedSources.h"
#include "apps/HomeStatIcons.h"
#include "apps/HomeWidgets.h"
#include "apps/NavPath.h"
#include "components/BigText.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaRegistry.h"
#include "ttl/TtlSystemFiles.h"

#if TTA_ENABLED
#include "tta/engine/Engine.h"
#endif

namespace apps {
namespace {
bool openLibraryIndex(const GfxRenderer& renderer, library::LibraryIndexFile& index);

constexpr int kSection = 12;  // between the book card, the boxes and the numbers
constexpr int kRadius = 8;
constexpr int kDot = 8;
constexpr int kDotGap = 10;
constexpr int kDotsZone = 28;  // above the button hints
constexpr int kBigFont = NOTOSANS_18_FONT_ID;
constexpr const char* kDash = "\xE2\x80\x93";  // a number not known yet
// Menu rows (shared by draw and touch hit-tests).
constexpr int kMenuTop = 40;
constexpr int kMenuRowH = 88;
constexpr int kMenuRowGap = 12;
constexpr int kWidgetGap = 8;  // between the News / Blog boxes (HomeWidgets)
// News / Blogs pages: a title, then one source per row.
constexpr int kFeedTitleFont = NOTOSANS_18_FONT_ID;
constexpr int kFeedTop = 70;
constexpr int kFeedRowH = 74;
constexpr int kFeedNameFont = UI_12_FONT_ID;  // between the News / Blog boxes (HomeWidgets)

int hintsTop(const GfxRenderer& renderer) {
  return renderer.getScreenHeight() - UITheme::getInstance().getMetrics().buttonHintsHeight;
}

// The random book stays the same for the whole power-on session (picked once: one index read).
bool pickRandomBook(const GfxRenderer& renderer, RecentBook& out) {
  static RecentBook cached;
  static bool picked = false;
  if (picked) {
    if (cached.path.empty() || RecentBooksStore::isMissing(cached)) return false;
    out = cached;
    return true;
  }
  picked = true;
  struct LibraryReader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<LibraryReader>();
  if (!reader || !openLibraryIndex(renderer, reader->index)) return false;
  library::LibraryIndexFile& index = reader->index;
  const uint16_t books = index.bookCount();
  for (int tries = 0; books > 0 && tries < 4; ++tries) {
    RecentBook book;
    const auto row = static_cast<uint16_t>(esp_random() % books);
    if (!index.readRecord(index.ordinalForRow(library::SortOrder::RecentDesc, row), reader->record) ||
        !index.readPath(reader->record, book.path) || isAppDocument(book.path) || RecentBooksStore::isMissing(book))
      continue;
    if (!index.readTitle(reader->record, book.title) && !index.readName(reader->record, book.title)) continue;
    index.readAuthor(reader->record, book.author);
    cached = std::move(book);
    out = cached;
    return true;
  }
  return false;
}

// Opens the library index, building it once when it is missing (with the theme's rebuilding popup).
bool openLibraryIndex(const GfxRenderer& renderer, library::LibraryIndexFile& index) {
  if (index.open(library::libraryIndexPath())) return true;
  index.close();
  GUI.drawPopup(renderer, tr(STR_LIBRARY_REBUILDING));
  library::BuildStats stats;
  return library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) &&
         index.open(library::libraryIndexPath());
}

HomeStats loadStats() {
  HomeStats stats;
#if TTA_ENABLED
  tta::engine::HomeNumbers numbers;
  if (tta::engine::homeNumbers(numbers)) {
    stats = HomeStats{true, numbers.minutesToday, numbers.streakDays, numbers.pagesWeek, numbers.articlesWeek};
  }
#endif
  return stats;
}

constexpr int kPages = kHomePages;

int dotsLeft(const GfxRenderer& renderer) {
  return (renderer.getScreenWidth() - (kPages * kDot + (kPages - 1) * kDotGap)) / 2;
}

// Touch: the page whose dot is under (x, y), with finger-sized slop around the small dots; -1 = none.
int dotAt(const GfxRenderer& renderer, const int x, const int y) {
  const int zoneBottom = hintsTop(renderer);
  if (y < zoneBottom - kDotsZone - 8 || y >= zoneBottom + 8) return -1;
  const int pitch = kDot + kDotGap;
  const int rel = x - dotsLeft(renderer) + kDotGap / 2;
  if (rel < 0 || rel >= kPages * pitch) return -1;
  return rel / pitch;
}

void drawDots(const GfxRenderer& renderer, const HomePage page) {
  int x = dotsLeft(renderer);
  const int y = hintsTop(renderer) - kDotsZone / 2 - kDot / 2;
  for (int i = 0; i < kPages; ++i, x += kDot + kDotGap) {
    if (i == static_cast<int>(page)) {
      renderer.fillRoundedRect(x, y, kDot, kDot, kDot / 2, Color::Black);
    } else {
      renderer.drawRoundedRect(x, y, kDot, kDot, 1, kDot / 2, true);
    }
  }
}

// "Random" tag, top right inside the book card, in the boxes' small font.
void drawRandomTag(const GfxRenderer& renderer, const int cardRight, const int cardTop) {
  constexpr int kPadX = 6;
  constexpr int kPadY = 2;
  constexpr int kInset = 10;
  const char* tag = "Random";
  const int w = renderer.getTextWidth(SMALL_FONT_ID, tag) + 2 * kPadX;
  const int h = renderer.getLineHeight(SMALL_FONT_ID) + 2 * kPadY;
  const int x = cardRight - w - kInset;
  const int y = cardTop + kInset;
  renderer.fillRoundedRect(x, y, w, h, 4, Color::White);
  renderer.drawRoundedRect(x, y, w, h, 1, 4, true);
  renderer.drawText(SMALL_FONT_ID, x + kPadX, y + kPadY, tag, true);
}

// Light dotted line (every other pixel), horizontal or vertical.
void dottedLine(const GfxRenderer& renderer, const int x, const int y, const int length, const bool horizontal) {
  for (int i = 0; i < length; i += 2) renderer.drawPixel(x + (horizontal ? i : 0), y + (horizontal ? 0 : i), true);
}

// A 32x32 icon drawn bigger (3/2) as a faint watermark (one pixel in four) at the top-left corner of a quarter.
void drawStatIcon(const GfxRenderer& renderer, const int x, const int y, const uint8_t* bits) {
  constexpr int kBig = kIconSize * 3 / 2;
  for (int row = 0; row < kBig; ++row) {
    for (int col = 0; col < kBig; ++col) {
      const int sr = row * 2 / 3;
      const int sc = col * 2 / 3;
      const bool ink = ((bits[sr * 4 + sc / 8] >> (7 - sc % 8)) & 1) == 0;
      if (ink && (x + col) % 2 == 0 && (y + row) % 2 == 0) renderer.drawPixel(x + col, y + row, true);
    }
  }
}

// Grey text: drawn black, then every other pixel of its box cleared (the box sits on white).
void drawGreyText(const GfxRenderer& renderer, const int fontId, const int x, const int y, const char* text) {
  renderer.drawText(fontId, x, y, text, true);
  const int w = renderer.getTextWidth(fontId, text);
  const int h = renderer.getLineHeight(fontId);
  for (int row = 0; row < h; ++row) {
    for (int col = (row & 1); col < w; col += 2) renderer.drawPixel(x + col, y + row, false);
  }
}

// One quarter: the watermark icon in the top-left corner; the big number and its grey label centred in the quarter.
void drawStat(const GfxRenderer& renderer, const Rect& cell, const bool known, const uint32_t value, const char* label,
              const uint8_t* icon) {
  constexpr int kInset = 10;
  constexpr int kNumberScale = 512;  // the bold 18 pt digits at twice the size
  char text[12];
  std::snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(value));
  const char* number = known ? text : kDash;
  const int ascent = renderer.getFontAscenderSize(kBigFont) * kNumberScale / 256;
  const int labelH = renderer.getLineHeight(SMALL_FONT_ID);
  drawStatIcon(renderer, cell.x + kInset, cell.y + kInset, icon);
  const int baseline = cell.y + (cell.height - ascent - labelH - 6) / 2 + ascent;
  drawBigTextAt(renderer, number, cell.x + (cell.width - bigTextWidth(renderer, number, kNumberScale)) / 2, baseline,
                kNumberScale);
  drawGreyText(renderer, SMALL_FONT_ID, cell.x + (cell.width - renderer.getTextWidth(SMALL_FONT_ID, label)) / 2,
               baseline + 6, label);
}

// A thin box split in four by light dotted lines; the numbers sit in the middle of each quarter.
void drawStats(const GfxRenderer& renderer, const Rect& box, const HomeStats& stats) {
  renderer.drawRoundedRect(box.x, box.y, box.width, box.height, 1, kRadius, true);
  const int halfW = box.width / 2;
  const int halfH = box.height / 2;
  dottedLine(renderer, box.x + halfW, box.y + kRadius, box.height - 2 * kRadius, false);
  dottedLine(renderer, box.x + kRadius, box.y + halfH, box.width - 2 * kRadius, true);
  drawStat(renderer, Rect{box.x, box.y, halfW, halfH}, stats.known, stats.minutesToday, "min today", kStatIconClock);
  drawStat(renderer, Rect{box.x + halfW, box.y, halfW, halfH}, stats.known, stats.streakDays, "day streak",
           kStatIconFlame);
  drawStat(renderer, Rect{box.x, box.y + halfH, halfW, box.height - halfH}, stats.known, stats.pagesWeek,
           "pages, 7 days", kStatIconPages);
  drawStat(renderer, Rect{box.x + halfW, box.y + halfH, halfW, box.height - halfH}, stats.known, stats.articlesWeek,
           "articles, 7 days", kStatIconArticles);
}

// Home 2: one menu row, icon then label, both centred on the row's middle line.
void drawRow(const GfxRenderer& renderer, const Rect& rect, const char* label, const uint8_t* icon, const bool dot,
             const bool focused) {
  constexpr int kPadX = 16;
  constexpr int kIconGap = 14;
  constexpr int kRadiusRow = 6;
  if (focused) renderer.fillRoundedRect(rect.x, rect.y, rect.width, rect.height, kRadiusRow, Color::LightGray);
  const int iconX = rect.x + kPadX;
  const int iconY = rect.y + (rect.height - kIconSize) / 2;
  if (icon) drawIconBits(renderer, iconX, iconY, icon);
  if (dot) renderer.fillRect(iconX + kIconSize - 4, iconY - 4, 8, 8, true);
  const int textX = iconX + kIconSize + kIconGap;
  const std::string text = renderer.truncatedText(UI_12_FONT_ID, label, rect.x + rect.width - kPadX - textX);
  renderer.drawText(UI_12_FONT_ID, textX, rect.y + (rect.height - renderer.getLineHeight(UI_12_FONT_ID)) / 2,
                    text.c_str(), true);
}

// Left/right swipe: +1 = next screen (to the right), -1 = previous. A right swipe that starts at the left edge is
// the Back gesture (Button::Back), so it never switches screens.
int swipeScreenStep(const MappedInputManager& input, const MappedInputManager::SwipeDir swipe, const int screenWidth) {
  if (swipe == MappedInputManager::SwipeDir::Left) return 1;
  if (swipe != MappedInputManager::SwipeDir::Right) return 0;
  int sx = 0;
  input.wasSwipe(&sx, nullptr);
  return sx <= screenWidth / 4 ? 0 : -1;
}

}  // namespace

// First visible source row so that `focus` is on screen.
int feedFirst(const int count, const int focus, const int visible) {
  if (visible <= 0 || count <= visible) return 0;
  return std::clamp(focus - visible + 1, 0, count - visible);
}

int feedVisible(const Rect& area) { return std::max(1, (area.height - kFeedTop) / kFeedRowH); }

// Unread pill: black pill with the white count; a grey 0 when nothing is unread.
void drawUnreadPill(const GfxRenderer& renderer, const int right, const int cy, const int unread, const bool invert) {
  char text[8];
  std::snprintf(text, sizeof(text), "%u", static_cast<unsigned>(unread));
  const int font = UI_10_FONT_ID;
  const int textW = renderer.getTextWidth(font, text);
  const int textH = renderer.getLineHeight(font);
  if (unread == 0) {
    drawGreyText(renderer, font, right - textW - 8, cy - textH / 2, text);
    return;
  }
  const int h = 30;
  const int w = std::max(h, textW + 18);
  const int x = right - w;
  renderer.fillRoundedRect(x, cy - h / 2, w, h, h / 2, invert ? Color::White : Color::Black);
  renderer.drawText(font, x + (w - textW) / 2, cy - textH / 2, text, invert);
}

// A feed page: bold title over a rule, then the sources (name left, unread pill right) with dotted dividers.
void drawFeed(const GfxRenderer& renderer, const Rect& area, const char* title, const std::vector<FeedSource>& sources,
              const bool loaded, const int focus) {
  const int titleH = renderer.getLineHeight(kFeedTitleFont);
  renderer.drawText(kFeedTitleFont, area.x, area.y + 4, title, true, EpdFontFamily::BOLD);
  renderer.fillRect(area.x, area.y + titleH + 12, area.width, 2, true);
  if (sources.empty()) {
    if (loaded) {
      const char* empty = std::strcmp(title, "Blogs") == 0 ? "No blogs yet." : "No news yet.";
      drawGreyText(renderer, UI_12_FONT_ID, area.x + 8, area.y + kFeedTop + 16, empty);
    }
    return;
  }
  const int count = static_cast<int>(sources.size());
  const int visible = feedVisible(area);
  const int first = feedFirst(count, focus, visible);
  const bool invert = GUI.homeStyleSelectionInvertsText();
  for (int i = first; i < count && i < first + visible; ++i) {
    const FeedSource& source = sources[static_cast<size_t>(i)];
    const int y = area.y + kFeedTop + (i - first) * kFeedRowH;
    const bool focused = i == focus;
    if (focused)
      GUI.drawHomeStyleSelection(const_cast<GfxRenderer&>(renderer), Rect{area.x, y + 4, area.width, kFeedRowH - 8});
    const bool black = !(focused && invert);
    const int cy = y + kFeedRowH / 2;
    const int nameH = renderer.getLineHeight(kFeedNameFont);
    const std::string name = renderer.truncatedText(kFeedNameFont, source.name.c_str(), area.width - 16 - 64);
    if (source.unread == 0 && !focused) {
      drawGreyText(renderer, kFeedNameFont, area.x + 12, cy - nameH / 2, name.c_str());
    } else {
      renderer.drawText(kFeedNameFont, area.x + 12, cy - nameH / 2, name.c_str(), black, EpdFontFamily::BOLD);
    }
    drawUnreadPill(renderer, area.x + area.width - 12, cy, source.unread, focused && invert);
    if (i + 1 < count) dottedLine(renderer, area.x + 8, y + kFeedRowH - 1, area.width - 16, true);
  }
}

// A News / Blogs page reads its app's index once, when it opens (never per frame).
void HomeScreens::showPage(const HomePage page) {
  page_ = page;
  focus_ = 0;
  sourcesLoaded_ = false;
  if (feedPage()) loadFeed();
}

void HomeScreens::loadFeed() {
  sourcesApp_ = page_ == HomePage::Blogs ? "blogs" : "news";
  sources_.clear();
#if TTA_ENABLED
  if (Storage.exists(tta::appPath(sourcesApp_, "System", "app.json").c_str())) loadFeedSources(sourcesApp_, sources_);
#endif
  sourcesLoaded_ = true;
  if (needsTamil_ || !renderer_) return;
  std::vector<std::string> names(sources_.size());
  std::transform(sources_.begin(), sources_.end(), names.begin(), [](const FeedSource& source) { return source.name; });
  if (ttl::ttlAnyNeedsTamilFont(names)) {
    needsTamil_ = true;
    {
      RenderLock lock;
      ensureHomeTamilFont(*renderer_);
    }
  }
}

int stepFocus(const int focus, const int count, const int dir) {
  if (count <= 0) return 0;
  return (focus + count + dir) % count;
}

void HomeScreens::begin(GfxRenderer& renderer, std::vector<RecentBook>& books, const bool plugins,
                        const HomeMenuItem initial) {
  renderer_ = &renderer;
  hasBook_ = !books.empty();
  RecentBook random;
  randomBook_ = !hasBook_ && pickRandomBook(renderer, random);
  if (randomBook_) books.insert(books.begin(), std::move(random));
  buildHomeRows(rows_);
  needsTamil_ = homeNeedsTamilFont(rows_, books);
  tamilGuardTried_ = false;
  prepareHomeFonts(renderer, rows_, books);
  stats_ = loadStats();
  tileCount_ = 0;
  const auto add = [this](const HomeMenuItem item, const char* label, const uint8_t* icon) {
    tiles_[tileCount_++] = Tile{item, label, icon};
  };
  add(HomeMenuItem::FILE_BROWSER, tr(STR_BROWSE_FILES), builtinIcon("Folder"));
  add(HomeMenuItem::LIBRARY, tr(STR_LIBRARY), builtinIcon("Library"));
  if (plugins) add(HomeMenuItem::PLUGINS, tr(STR_PLUGINS), builtinIcon("Blocks"));
  add(HomeMenuItem::FILE_TRANSFER, tr(STR_FILE_TRANSFER), builtinIcon("Wifi"));
  add(HomeMenuItem::APPS, "Apps", builtinIcon("Blocks"));
  add(HomeMenuItem::SETTINGS_MENU, tr(STR_SETTINGS_TITLE), builtinIcon("Settings"));
  ttlDot_ = ttl::ttlHasPendingUpdate('F');
  appsDot_ = ttl::ttlHasPendingUpdate('A');
  land(initial);
  // Back from a source's articles opened on the News / Blogs page: that page, on the same row.
  if (const NavEntry* top = navTop();
      top && (top->screen == NavScreen::HomeNews || top->screen == NavScreen::HomeBlogs)) {
    NavEntry back;
    navPop(back);
    showPage(back.screen == NavScreen::HomeBlogs ? HomePage::Blogs : HomePage::News);
    if (back.row < sources_.size()) focus_ = back.row;
  }
}

// Back on the screen and row Home was left from; the first open starts on screen 1.
void HomeScreens::land(const HomeMenuItem initial) {
  page_ = HomePage::Reading;
  focus_ = 0;
  if (initial == HomeMenuItem::WIDGET_1 || initial == HomeMenuItem::WIDGET_2) {
    focus_ = static_cast<uint8_t>(widgetBase() + (initial == HomeMenuItem::WIDGET_2 ? 1 : 0));
    if (focus_ >= count()) focus_ = 0;
    return;
  }
  // Stage 4: coming back from an app (Apps row) lands on the Reading page, like a fresh boot. Back from the other
  // Menu rows (Library, Settings, ...) still returns to that row; NavPath still restores News / Blogs after this.
  if (initial == HomeMenuItem::APPS) return;
  // File transfer also opens the OPDS browser, so it comes back to that row.
  const HomeMenuItem row = initial == HomeMenuItem::OPDS_BROWSER ? HomeMenuItem::FILE_TRANSFER : initial;
  for (uint8_t i = 0; row != HomeMenuItem::NONE && i < tileCount_; ++i) {
    if (tiles_[i].item == row) {
      page_ = HomePage::Menu;
      focus_ = i;
      return;
    }
  }
  if (count() == 0) page_ = HomePage::Menu;  // nothing to select on screen 1
}

int HomeScreens::count() const {
  if (page_ == HomePage::Menu) return tileCount_;
  if (feedPage()) return static_cast<int>(sources_.size());
  return widgetBase() + rows_.widgets;
}

HomeMenuItem HomeScreens::itemAt(const int focus) const {
  if (page_ == HomePage::Menu) return focus < tileCount_ ? tiles_[focus].item : HomeMenuItem::NONE;
  const int widget = focus - widgetBase();
  return widget >= 0 && widget < rows_.widgets ? rows_.rows[widget].item : HomeMenuItem::NONE;
}

void HomeScreens::openSource(ActivityManager& manager) {
  if (!feedPage() || focus_ >= sources_.size()) return;
  navClear();
  navPush(NavEntry{page_ == HomePage::Blogs ? NavScreen::HomeBlogs : NavScreen::HomeNews, navAppOf(sourcesApp_.c_str()),
                   focus_, focus_});
  openFeedSource(sourcesApp_, focus_);
  manager.goToInstalledApp(sourcesApp_);
}

bool HomeScreens::openBox(const HomeMenuItem item, ActivityManager& manager) const {
  const HomeRow* row = findRow(rows_, item);
  if (!row) return false;
  openRow(*row, manager);
  return true;
}

// Touch boards: a tap on an item highlights and opens it; a held touch only moves the highlight.
bool HomeScreens::handleTouch(const MappedInputManager& input, HomeAction& action) {
  using RowTouch = MappedInputManager::RowTouch;
  if (!renderer_ || !input.hasTouch()) return false;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect content = UITheme::getInstance().getContentArea(*renderer_);
  const int x = content.x + metrics.contentSidePadding;
  const int width = content.width - 2 * metrics.contentSidePadding;
  int hit = -1;
  bool tap = false;
  int tx = 0;
  int ty = 0;
  if (input.wasScreenTapped(tx, ty)) {
    const int dot = dotAt(*renderer_, tx, ty);
    if (dot >= 0) {
      if (dot != static_cast<int>(page_)) {
        haptic_feedback::touchAction();
        showPage(static_cast<HomePage>(dot));
        action.redraw = true;
      }
      return true;
    }
  }
  if (feedPage()) {
    int row = -1;
    const auto touch = input.rowTouch(row, metrics.homeTopPadding + kFeedTop, kFeedRowH,
                                      static_cast<int>(sources_.size()), x, x + width, kFeedRowH);
    if (touch == RowTouch::None) return false;
    const Rect area{x, metrics.homeTopPadding, width, hintsTop(*renderer_) - kDotsZone - metrics.homeTopPadding};
    hit = row + feedFirst(static_cast<int>(sources_.size()), focus_, feedVisible(area));
    if (hit >= static_cast<int>(sources_.size())) return false;
    tap = touch == RowTouch::Tap;
  } else if (page_ == HomePage::Menu) {
    int row = -1;
    const auto touch = input.rowTouch(row, metrics.homeTopPadding + kMenuTop, kMenuRowH + kMenuRowGap, tileCount_, x,
                                      x + width, kMenuRowH);
    if (touch == RowTouch::None) return false;
    hit = row;
    tap = touch == RowTouch::Tap;
  } else {
    const bool down = input.wasScreenTouchDown(tx, ty);
    if (!down && !input.wasScreenTapped(tx, ty)) return false;
    tap = !down;
    if (cardIsItem() && tx >= content.x && tx < content.x + content.width && ty >= metrics.homeTopPadding &&
        ty < metrics.homeTopPadding + metrics.homeCoverTileHeight) {
      hit = 0;
    } else if (rows_.widgets > 0 && tx >= x && tx < x + width) {
      const int top = metrics.homeTopPadding + metrics.homeCoverTileHeight + kSection;
      const int boxH = widgetBoxHeight(*renderer_);
      const int rel = ty - top;
      if (rel >= 0 && rel / (boxH + kWidgetGap) < rows_.widgets && rel % (boxH + kWidgetGap) < boxH) {
        hit = widgetBase() + rel / (boxH + kWidgetGap);
      }
    }
    if (hit < 0) return false;
  }
  if (focus_ != hit) {
    focus_ = static_cast<uint8_t>(hit);
    action.redraw = true;
  }
  if (!tap) return true;
  haptic_feedback::touchAction();
  if (feedPage()) {
    action.openSource = true;
  } else if (bookFocused()) {
    action.openBook = true;
  } else {
    action.open = itemAt(focus_);
  }
  return true;
}

HomeAction HomeScreens::handle(const MappedInputManager& input) {
  using Button = MappedInputManager::Button;
  HomeAction action;
  // A long press of the front Left/Right keys switches screens; the release after it is swallowed by the manager,
  // so the selection moves on release (a short press) and never on the press that starts a hold.
  const bool holdRight = input.wasLongPressed(Button::Right, kSwitchHoldMs);
  const bool holdLeft = !holdRight && input.wasLongPressed(Button::Left, kSwitchHoldMs);
  if (holdRight || holdLeft) {
    const HomePage target = pageAfterHold(page_, holdRight);
    if (target != page_) {
      showPage(target);
      action.redraw = true;
    }
    return action;
  }
  // Touch: left/right swipes switch screens; taps on items open them.
  if (input.hasTouch()) {
    const int step = swipeScreenStep(input, input.wasSwipe(), renderer_ ? renderer_->getScreenWidth() : 0);
    if (step != 0) {
      const HomePage target = pageAfterHold(page_, step > 0);
      if (target != page_) {
        showPage(target);
        action.redraw = true;
      }
      return action;
    }
    if (handleTouch(input, action)) return action;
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
    action.openBook = true;  // Back resumes the book, as before (never the random one)
  } else if (input.wasReleased(Button::Confirm) && count() > 0) {
    if (feedPage()) {
      action.openSource = true;
    } else if (bookFocused()) {
      action.openBook = true;
    } else {
      action.open = itemAt(focus_);
    }
  }
  return action;
}

void HomeScreens::ensureFonts(GfxRenderer& renderer) {
  // Once per Home visit. No width probe: a missing Tamil letter draws as a box with width > 0.
  if (!needsTamil_ || tamilGuardTried_) return;
  tamilGuardTried_ = true;
  ensureHomeTamilFont(renderer);
}

void HomeScreens::draw(const GfxRenderer& renderer, const Rect& content) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int x = content.x + metrics.contentSidePadding;  // the book card's own edges
  const int width = content.width - 2 * metrics.contentSidePadding;
  const int limit = hintsTop(renderer) - kDotsZone;
  int y = metrics.homeTopPadding;
  if (feedPage()) {
    drawFeed(renderer, Rect{x, metrics.homeTopPadding, width, limit - metrics.homeTopPadding},
             page_ == HomePage::Blogs ? "Blogs" : "News", sources_, sourcesLoaded_, focus_);
  } else if (page_ == HomePage::Reading) {
    if (randomBook_) drawRandomTag(renderer, x + width, y);
    y += metrics.homeCoverTileHeight + kSection;
    if (rows_.widgets > 0) {
      drawWidgets(renderer, Rect{x, y, width, 0}, rows_, focus_ - widgetBase());
      y += widgetsHeight(renderer, rows_) + kSection;
    }
    drawStats(renderer, Rect{x, y, width, limit - y}, stats_);
  } else {
    // Rows of icon + text under a modest top margin; the same row height and gap for every row.
    y += kMenuTop;
    for (int i = 0; i < tileCount_; ++i, y += kMenuRowH + kMenuRowGap) {
      const Tile& tile = tiles_[i];
      const bool dot =
          (tile.item == HomeMenuItem::SETTINGS_MENU && ttlDot_) || (tile.item == HomeMenuItem::APPS && appsDot_);
      drawRow(renderer, Rect{x, y, width, kMenuRowH}, tile.label, tile.icon, dot, i == focus_);
    }
  }
  drawDots(renderer, page_);
}

}  // namespace apps
