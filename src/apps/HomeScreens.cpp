// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/HomeScreens.h"

#include <Arduino.h>
#include <Bitmap.h>
#include <BoardConfig.h>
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
#include "apps/AppIcon.h"
#include "apps/AppRegistry.h"
#include "apps/HomeLayout.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlRedesignUi.h"
#include "ttl/TtlSystemFiles.h"

namespace apps {
namespace {

bool openLibraryIndex(const GfxRenderer& renderer, library::LibraryIndexFile& index);

constexpr int kCardTop = 42;
constexpr int kCardHeight = 196;  // 0.20.4: the cover fills the card (188 px thumbnail, no border)
constexpr int kRowsTop = 252;
constexpr int kGridTop = 252;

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

// Light dotted line (every other pixel), horizontal.
void dottedLine(const GfxRenderer& renderer, const int x, const int y, const int length) {
  for (int i = 0; i < length; i += 2) renderer.drawPixel(x + i, y, true);
}

// Draws the book's cached cover thumbnail 1:1 (CrossPoint style: never rescale a dithered thumb), or a plain
// book outline. The thumb is generated once at kHomeCoverThumbH and streamed from SD.
void drawCover(const GfxRenderer& renderer, const RecentBook* book, const int x, const int y, const int w,
               const int h) {
  bool drawn = false;
  if (book && !book->coverBmpPath.empty()) {
    const std::string path = UITheme::getCoverThumbPath(book->coverBmpPath, kHomeCoverThumbH);
    HalFile file;
    if (Storage.exists(path.c_str()) && Storage.openFileForRead("HOME", path, file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() > 0 && bitmap.getHeight() > 0) {
        const int bw = bitmap.getWidth();
        const int bh = bitmap.getHeight();
        if (bw <= w + 8 && bh <= h + 2) {
          // Centre in the slot and crop anything wider than it (narrow slots keep the art 1:1).
          const int dx = x + (w - bw) / 2;
          const int dy = y + (h - bh) / 2;
          const auto clip = renderer.getClipRect();
          const int left = std::max({x, dx, clip[0]});
          const int top = std::max({y, dy, clip[1]});
          const int right = std::min({x + w, dx + bw, clip[0] + clip[2]});
          const int bottom = std::min({y + h, dy + bh, clip[1] + clip[3]});
          renderer.setClipRect(left, top, std::max(0, right - left), std::max(0, bottom - top));
          renderer.drawBitmap(bitmap, dx, dy, bw, bh);
          renderer.setClipRect(clip[0], clip[1], clip[2], clip[3]);
          renderer.drawRect(std::max(x, dx), std::max(y, dy), std::min(w, bw), std::min(h, bh), true);
        } else {
          int dw = w;
          int dh = bh * w / bw;
          if (dh > h) {
            dh = h;
            dw = bw * h / bh;
          }
          renderer.drawBitmap(bitmap, x + (w - dw) / 2, y + (h - dh) / 2, dw, dh);
          renderer.drawRect(x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, true);
        }
        drawn = true;
      }
      file.close();
    }
  }
  if (!drawn) {
    renderer.drawRect(x, y, w, h, true);
    renderer.fillRect(x + 2, y + 2, 5, h - 4, true);
    drawIconBits(renderer, x + (w - kIconSize) / 2 + 2, y + (h - kIconSize) / 2, builtinIcon("Book"));
  }
}

// "Random" tag, top right inside the card.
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

const char* entryLabel(const int entry, const bool shortTtl) {
  switch (static_cast<HomeEntry>(entry)) {
    case HomeEntry::News:
      return "News";
    case HomeEntry::Blogs:
      return "Blogs";
    case HomeEntry::Magazine:
      return "Magazine";
    case HomeEntry::Library:
      return "Library";
    case HomeEntry::BrowseFiles:
      return "Browse Files";
    case HomeEntry::Settings:
      return "Settings";
    case HomeEntry::Ttl:
    default:
      return shortTtl ? "TTL" : "Teeny Tiny Library";
  }
}

}  // namespace

int stepFocus(const int focus, const int count, const int dir) { return homeStepFocus(focus, count, dir); }

// cppcheck-suppress functionStatic
HomeMenuItem HomeScreens::entryItem(const int entry) const {
  switch (static_cast<HomeEntry>(entry)) {
    case HomeEntry::News:
      return HomeMenuItem::NEWS;
    case HomeEntry::Blogs:
      return HomeMenuItem::BLOGS;
    case HomeEntry::Magazine:
      return HomeMenuItem::MAGAZINE;
    case HomeEntry::Library:
      return HomeMenuItem::LIBRARY;
    case HomeEntry::BrowseFiles:
      return HomeMenuItem::FILE_BROWSER;
    case HomeEntry::Settings:
      return HomeMenuItem::SETTINGS_MENU;
    case HomeEntry::Ttl:
    default:
      return HomeMenuItem::TTL;
  }
}

void HomeScreens::begin(GfxRenderer& renderer, std::vector<RecentBook>& books, const bool plugins,
                        const HomeMenuItem initial) {
  (void)plugins;
  renderer_ = &renderer;
  books_ = &books;
  const bool hasBook = !books.empty();
  RecentBook random;
  randomBook_ = !hasBook && pickRandomBook(renderer, random);
  if (randomBook_) books.insert(books.begin(), std::move(random));
  cardShown_ = !books.empty();
  HomeRows rows;
  needsTamil_ = homeNeedsTamilFont(rows, books);
  tamilGuardTried_ = false;
  prepareHomeFonts(renderer, rows, books);
  static constexpr const char* kFeedApps[3] = {"news", "blogs", "magazine"};
  for (int i = 0; i < 3; ++i) appIcons_[i] = appIcon(kFeedApps[i], nullptr, iconBuf_[i]);
  land(initial);
}

void HomeScreens::land(const HomeMenuItem initial) {
  focus_ = 0;
  for (int e = 0; e < kHomeEntries; ++e) {
    if (entryItem(e) == initial) {
      focus_ = e + (cardShown_ ? 1 : 0);
      return;
    }
  }
}

void HomeScreens::activate(HomeAction& action) const {
  const int entry = homeEntryAt(focus_, cardShown_);
  if (entry < 0) {
    action.openBook = true;
    return;
  }
  action.open = entryItem(entry);
}

bool HomeScreens::handleTouch(const MappedInputManager& input, HomeAction& action) {
  if (!renderer_ || !input.hasTouch()) return false;
  int tx = 0;
  int ty = 0;
  const bool down = input.wasScreenTouchDown(tx, ty);
  if (!down && !input.wasScreenTapped(tx, ty)) return false;
  const bool tap = !down;
  const int width = renderer_->getScreenWidth();
  const auto& metrics = UITheme::getInstance().getMetrics();
  int hit = -1;  // focus position
  if (cardShown_ && tx >= metrics.contentSidePadding && tx < width - metrics.contentSidePadding && ty >= kCardTop &&
      ty < kCardTop + kCardHeight) {
    hit = 0;
  } else {
    const HomeGrid grid = homeGrid(width, kGridTop, renderer_->getScreenHeight() - 12);
    const int entry = homeGridHit(grid, width, tx, ty);
    if (entry >= 0) hit = entry + (cardShown_ ? 1 : 0);
  }
  if (hit < 0) return false;
  if (focus_ != hit) {
    focus_ = hit;
    action.redraw = true;
  }
  if (!tap) return true;
  haptic_feedback::touchAction();
  activate(action);
  return true;
}

HomeAction HomeScreens::handle(const MappedInputManager& input) {
  using Button = MappedInputManager::Button;
  HomeAction action;
  if (input.hasTouch() && handleTouch(input, action)) return action;
  const auto swipe = input.wasSwipe();
  const int count = homeFocusCount(cardShown_);
  const int dir =
      input.wasReleased(Button::NavNext) || swipe == MappedInputManager::SwipeDir::Up
          ? 1
          : (input.wasReleased(Button::NavPrevious) || swipe == MappedInputManager::SwipeDir::Down ? -1 : 0);
  if (dir != 0) {
    focus_ = homeStepFocus(focus_, count, dir);
    action.redraw = true;
    return action;
  }
  // 0.20.6: Back on Home does nothing (the X4 Pro Home key tap is Back too); Select or a tap on the card resumes.
  if (input.wasReleased(Button::Confirm)) {
    activate(action);
  }
  return action;
}

// cppcheck-suppress functionStatic
bool HomeScreens::openBox(const HomeMenuItem, ActivityManager&) const { return false; }
// cppcheck-suppress functionStatic
void HomeScreens::openSource(ActivityManager&) {}

void HomeScreens::ensureFonts(GfxRenderer& renderer) {
  if (!needsTamil_ || tamilGuardTried_) return;
  tamilGuardTried_ = true;
  ensureHomeTamilFont(renderer);
}

void HomeScreens::draw(const GfxRenderer& renderer, const Rect& content) const {
  const int width = renderer.getScreenWidth();
  const int hx = ttl::ui::kSide;
  const int hcardW = width - 2 * ttl::ui::kSide;
  (void)content;

  if (!BoardConfig::hasTouch()) {
    ttl::ui::drawHeader(renderer, "Teeny Tiny Library");
    const RecentBook* book = (cardShown_ && books_ && !books_->empty()) ? &books_->front() : nullptr;
    const bool cardFocused = cardShown_ && focus_ == 0;
    int y = ttl::ui::kHeaderBottom + 8;
    if (cardShown_) {
      constexpr int cardH = 200;
      if (cardFocused) ttl::ui::ditherFill(renderer, hx, y, hcardW, cardH);
      renderer.drawRect(hx, y, hcardW, cardH, true);
      if (!book) {
        renderer.drawText(UI_12_FONT_ID, hx + 16, y + 70, tr(STR_NO_OPEN_BOOK), true, EpdFontFamily::BOLD);
        renderer.drawText(UI_10_FONT_ID, hx + 16, y + 104, tr(STR_START_READING), true);
      } else {
        constexpr int coverH = kHomeCoverThumbH;
        constexpr int coverW = 125;
        const int coverX = hx + 8;
        const int coverY = y + (cardH - coverH) / 2;
        drawCover(renderer, book, coverX, coverY, coverW, coverH);
        if (randomBook_) drawRandomTag(renderer, hx + hcardW, y);
        const int textX = coverX + coverW + 16;
        const int textW = hx + hcardW - 12 - textX;
        int ty = y + 14;
        renderer.drawText(SMALL_FONT_ID, textX, ty, randomBook_ ? "RANDOM BOOK" : "CONTINUE READING", true,
                          EpdFontFamily::BOLD);
        ty += renderer.getLineHeight(SMALL_FONT_ID) + 8;
        const auto lines =
            renderer.wrappedText(NOTOSANS_18_FONT_ID, book->title.c_str(), textW, 3, EpdFontFamily::BOLD);
        const bool tamil = ttl::ui::hasTamil(book->title.c_str());
        (void)tamil;
        const int titleFont = UI_12_FONT_ID;
        const auto tlines =
            tamil ? renderer.wrappedText(titleFont, book->title.c_str(), textW, 3, EpdFontFamily::BOLD) : lines;
        for (const auto& line : tlines) {
          renderer.drawText(titleFont, textX, ty, line.c_str(), true, EpdFontFamily::BOLD);
          ty += renderer.getLineHeight(titleFont);
        }
        if (!book->author.empty()) {
          ty += 4;
          renderer.drawText(UI_12_FONT_ID, textX, ty,
                            renderer.truncatedText(UI_12_FONT_ID, book->author.c_str(), textW).c_str(), true);
        }
        if (progress_ >= 0) {
          const int pct = std::clamp(progress_, 0, 100);
          char pctText[8];
          std::snprintf(pctText, sizeof(pctText), "%d%%", pct);
          const int barY = y + cardH - 20;
          const int pw = renderer.getTextWidth(UI_10_FONT_ID, pctText, EpdFontFamily::BOLD);
          renderer.drawText(UI_10_FONT_ID, textX + textW - pw, barY - renderer.getLineHeight(UI_10_FONT_ID) - 2,
                            pctText, true, EpdFontFamily::BOLD);
          ttl::ui::drawProgress(renderer, textX, barY, textW, 10, pct);
        }
      }
      y += cardH + 10;
    }
    y += ttl::ui::drawSectionLabel(renderer, hx, y, "APPS & MENU");
    const int focusedEntry = homeEntryAt(focus_, cardShown_);
    const uint8_t* icons[kHomeEntries] = {appIcons_[0],
                                          appIcons_[1],
                                          appIcons_[2],
                                          builtinIcon("Library"),
                                          builtinIcon("Folder"),
                                          builtinIcon("Settings"),
                                          kTtlIcon};
    const int bottom = ttl::ui::contentBottom(renderer) - 4;
    const int rowH = std::min<int>(ttl::ui::kShortRowHeight, (bottom - y) / kHomeEntries);
    for (int e = 0; e < kHomeEntries; ++e) {
      ttl::ui::Row row;
      row.title = entryLabel(e, false);
      row.icon = icons[e];
      row.chevron = true;
      row.selected = e == focusedEntry;
      row.divider = e + 1 < kHomeEntries;
      ttl::ui::drawRow(renderer, hx, y, hcardW, rowH, row);
      if (e == static_cast<int>(HomeEntry::Ttl) && (ttl::ttlHasPendingUpdate('F') || ttl::ttlHasPendingUpdate('A'))) {
        renderer.fillRect(hx + hcardW - 44, y + rowH / 2 - 5, 10, 10, true);
      }
      y += rowH;
    }
    return;
  }

  // Touch board (Pro stage restyles this): unchanged v0.20.6 layout.
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int x = metrics.contentSidePadding;
  const int cardW = width - 2 * metrics.contentSidePadding;

  // Continue Reading card
  const bool cardFocused = cardShown_ && focus_ == 0;
  const HomeRect card{x, kCardTop, cardW, kCardHeight};
  if (cardFocused) GUI.drawHomeStyleSelection(const_cast<GfxRenderer&>(renderer), Rect{card.x, card.y, card.w, card.h});
  const RecentBook* book = (cardShown_ && books_ && !books_->empty()) ? &books_->front() : nullptr;
  if (!book) {
    renderer.drawText(UI_12_FONT_ID, card.x + 16, card.y + 70, tr(STR_NO_OPEN_BOOK), true, EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, card.x + 16, card.y + 104, tr(STR_START_READING), true);
  } else {
    constexpr int coverH = kHomeCoverThumbH;
    constexpr int coverW = 125;
    const int coverX = card.x + 4;
    const int coverY = card.y + (card.h - coverH) / 2;
    drawCover(renderer, book, coverX, coverY, coverW, coverH);
    if (randomBook_) drawRandomTag(renderer, card.x + card.w, card.y);
    const int textX = coverX + coverW + 20;
    const int textRight = card.x + card.w - 16;
    const int textW = textRight - textX;
    const auto lines = renderer.wrappedText(UI_12_FONT_ID, book->title.c_str(), textW, 3, EpdFontFamily::BOLD);
    const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
    const int smallH = renderer.getLineHeight(UI_10_FONT_ID);
    const int titleBlock = titleH * static_cast<int>(lines.size());
    const int authorH = book->author.empty() ? 0 : smallH * 3 / 2;
    constexpr int progressGap = 12;
    constexpr int barGap = 2;
    constexpr int barH = 4;
    const int progressH = progress_ >= 0 ? progressGap + smallH + barGap + barH : 0;
    int y = coverY + coverH / 2 - (titleBlock + authorH + progressH) / 2;
    for (const auto& line : lines) {
      renderer.drawText(UI_12_FONT_ID, textX, y, line.c_str(), true, EpdFontFamily::BOLD);
      y += titleH;
    }
    if (!book->author.empty()) {
      const std::string author = renderer.truncatedText(UI_10_FONT_ID, book->author.c_str(), textW);
      y += smallH / 2;
      renderer.drawText(UI_10_FONT_ID, textX, y, author.c_str(), true);
      y += smallH;
    }
    if (progress_ >= 0) {
      const int pct = std::clamp(progress_, 0, 100);
      char pctText[8];
      std::snprintf(pctText, sizeof(pctText), "%d%%", pct);
      const int progressY = y + progressGap;
      renderer.drawText(UI_10_FONT_ID, textX, progressY, pctText, true, EpdFontFamily::BOLD);
      const int barY = progressY + smallH + barGap;
      renderer.drawRect(textX, barY, textW, barH, true);
      renderer.fillRect(textX + 1, barY + 1, textW - 2, barH - 2, false);
      renderer.fillRect(textX + 1, barY + 1, (textW - 2) * pct / 100, barH - 2, true);
    }
  }

  const int focusedEntry = homeEntryAt(focus_, cardShown_);
  const uint8_t* icons[kHomeEntries] = {
      appIcons_[0], appIcons_[1], appIcons_[2], builtinIcon("Library"), builtinIcon("Folder"), builtinIcon("Settings"),
      kTtlIcon};

  // Touch board: equal square buttons, 3 + 3 + 1, TTL centred on the last row.
  const HomeGrid grid = homeGrid(width, kGridTop, renderer.getScreenHeight() - 12);
  for (int e = 0; e < kHomeEntries; ++e) {
    const HomeRect r = homeGridRect(grid, width, e);
    const bool focused = e == focusedEntry;
    if (focused) GUI.drawHomeStyleSelection(const_cast<GfxRenderer&>(renderer), Rect{r.x, r.y, r.w, r.h});
    renderer.drawRoundedRect(r.x, r.y, r.w, r.h, 2, 16, true);
    if (icons[e])
      drawIconBits(renderer, r.x + (r.w - kIconSize) / 2, r.y + r.h * 38 / 146 - kIconSize / 2 + 18, icons[e]);
    const char* label = entryLabel(e, true);
    const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
    if (std::strcmp(label, "Browse Files") == 0) {
      int ly = r.y + r.h - 14 - 2 * lineH;
      for (const char* part : {"Browse", "Files"}) {
        renderer.drawText(UI_10_FONT_ID,
                          r.x + (r.w - renderer.getTextWidth(UI_10_FONT_ID, part, EpdFontFamily::BOLD)) / 2, ly, part,
                          true, EpdFontFamily::BOLD);
        ly += lineH;
      }
    } else {
      renderer.drawText(UI_10_FONT_ID,
                        r.x + (r.w - renderer.getTextWidth(UI_10_FONT_ID, label, EpdFontFamily::BOLD)) / 2,
                        r.y + r.h - 18 - lineH, label, true, EpdFontFamily::BOLD);
    }
  }
}

}  // namespace apps
