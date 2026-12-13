// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

// UI MOCK ONLY (home3-rack-mock). See HomeRackMock.h.

#include "apps/HomeRackMock.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalStorage.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "apps/HomeScreens.h"
#include "fontIds.h"
#include "ttl/TtlScriptFont.h"

namespace apps::rackmock {
namespace {

struct Book {
  const char* title;
  const char* author;
  bool cover;
  uint8_t progress;  // 0 not started, 100 finished
};

// Raja's 28 portal books (ttl-portal-prod-db, 13 Dec 2026), title order. Progress values are sample data.
constexpr Book kBooks[] = {
    {"1984", "George Orwell", true, 0},
    {"Atomic Habits", "James Clear", true, 35},
    {"B00AO3K00I", "Maria Konnikova", true, 0},
    {"Captain Roger", "J. Krish", true, 100},
    {"Deep Work", "Cal Newport", true, 0},
    {"Dheerkadharisi", "\u0b95\u0bb2\u0bc0\u0bb2\u0bcd \u0b9c\u0bbf\u0baa\u0bcd\u0bb0\u0bbe\u0ba9\u0bcd", true, 0},
    {"Dune", "Frank Herbert", true, 62},
    {"Frankenstein", "Mary Shelley", false, 0},
    {"Ghosts Book 1 Excerpt", "", true, 0},
    {"Pepper&Carrot \u2014 Episode 1", "David Revoy", true, 0},
    {"Ponniyin Selvan", "Kalki", true, 12},
    {"Pride and Prejudice", "Jane Austen", true, 0},
    {"Pride and Prejudice", "Jane Austen", true, 0},
    {"Quote of the Day, Week 1", "Teeny Tiny Library", false, 0},
    {"Sapiens", "Yuval Noah Harari", true, 0},
    {"The Adventures of Sherlock Holmes", "Arthur Conan Doyle", true, 100},
    {"The Alchemist", "Paulo Coelho", true, 0},
    {"The Count of Monte Cristo", "Alexandre Dumas", false, 0},
    {"The Gift of the Magi", "O. Henry", true, 0},
    {"The Great Gatsby", "F. Scott Fitzgerald", true, 0},
    {"The Psychology of Money", "Morgan Housel", true, 80},
    {"Thinking, Fast and Slow", "Daniel Kahneman", true, 0},
    {"To Kill a Mockingbird", "Harper Lee", true, 0},
    {"kozhumbu vazhiye payanam", "\u0bb5\u0bbf\u0ba4\u0bcd\u0baf\u0bbe\u0b9a\u0bbe\u0b95\u0bb0\u0bcd", true, 0},
    {"\u0b9a\u0bb2\u0ba9\u0bae\u0bcd", "\u0b8e\u0ba9\u0bcd. \u0b8e\u0bb8\u0bcd. \u0ba4\u0bb0\u0ba9\u0bcd", false, 0},
    {"\u0b9a\u0bc6\u0bae\u0bcd\u0baa\u0bc1 \u0bae\u0bb0\u0b99\u0bcd\u0b95\u0bb3\u0bbf\u0ba9\u0bcd \u0bae\u0bb0\u0bcd\u0bae\u0bae\u0bcd", "\u0b9a\u0bc1.\u0b9a\u0bcb\u0bae\u0bc1", true, 45},
    {"\u0b89\u0ba9\u0bcd\u0ba9\u0bc8 \u0ba8\u0bc0 \u0b85\u0bb1\u0bbf\u0bb5\u0bbe\u0baf\u0bcd!", "\u0ba8\u0bbf\u0bb0\u0bcd\u0bae\u0bb2\u0bbe \u0bb0\u0bbe\u0b95\u0bb5\u0ba9\u0bcd", false, 0},
    {"\u0b95\u0bb0\u0bbf\u0baa\u0bcd\u0baa\u0bc1 \u0bae\u0ba3\u0bbf\u0b95\u0bb3\u0bcd", "\u0bb0\u0bbe\u0b9c\u0bae\u0bcd \u0b95\u0bbf\u0bb0\u0bc1\u0bb7\u0bcd\u0ba3\u0ba9\u0bcd", false, 0},
};
constexpr int kCount = sizeof(kBooks) / sizeof(kBooks[0]);

constexpr int kLeft = 20;
constexpr int kWidth = 440;
constexpr int kTop = 40;
constexpr int kBottom = 732;  // above the page dots
constexpr int kRadius = 6;

Scene gScene = Scene::None;
bool gB = false;
int gSel = 0;

int perPage() { return gB ? 24 : 9; }
int cols() { return gB ? 8 : 3; }

void dotted(const GfxRenderer& r, int x, int y, int len, bool horizontal) {
  for (int i = 0; i < len; i += 2) r.drawPixel(x + (horizontal ? i : 0), y + (horizontal ? 0 : i), true);
}

// Selected book: the dotted dark-grey pixel background used on Home 1 and Home 2.
void selection(const GfxRenderer& r, int x, int y, int w, int h) {
  r.fillRoundedRect(x, y, w, h, kRadius, Color::LightGray);
}

// Thin progress line on the cover's top edge; a finished book gets a small corner mark instead.
void progressLine(const GfxRenderer& r, int x, int y, int w, uint8_t progress) {
  if (progress == 0) return;
  if (progress >= 100) {
    r.fillRect(x + w - 14, y, 14, 14, true);
    r.drawLine(x + w - 11, y + 7, x + w - 8, y + 10, true);
    r.drawLine(x + w - 8, y + 10, x + w - 3, y + 4, true);
    r.drawLine(x + w - 11, y + 8, x + w - 8, y + 11, true);
    return;
  }
  r.fillRect(x, y, w * progress / 100, 3, true);
}

bool drawCover(const GfxRenderer& r, int index, int x, int y, int w, int h, const char* tag) {
  if (!kBooks[index].cover) return false;
  char path[40];
  std::snprintf(path, sizeof(path), "/TTL/rack/%02d-%s.bmp", index, tag);
  HalFile file;
  if (!Storage.openFileForRead("TTL", path, file)) return false;
  Bitmap bitmap(file, true);
  if (bitmap.parseHeaders() != BmpReaderError::Ok) return false;
  return r.drawBitmap(bitmap, x, y, w, h);
}

// A book without a cover: plain 1 px frame with its title.
// Progress: a 3 px line lying on the shelf under the cover, as wide as the read share.
void progressUnder(const GfxRenderer& r, int x, int shelfY, int w, uint8_t progress) {
  if (progress == 0 || progress >= 100) return;
  r.fillRect(x, shelfY - 3, w * progress / 100, 3, true);
}

// Finished: a small bookmark ribbon at the cover's top right corner.
void readMark(const GfxRenderer& r, int x, int y, int w) {
  const int bx = x + w - 16;
  r.fillRect(bx, y, 11, 16, true);
  for (int i = 0; i < 5; ++i) r.drawLine(bx + i, y + 15 - i, bx + 10 - i, y + 15 - i, false);
}

void textCover(const GfxRenderer& r, int index, int x, int y, int w, int h) {
  r.fillRect(x, y, w, h, false);
  r.drawRect(x, y, w, h, 1, true);
  // Mock: a single long word is split by hand ("Franken-" / "stein").
  std::string title = kBooks[index].title;
  if (index == 7) title = "Franken- stein";
  auto lines = r.wrappedText(SMALL_FONT_ID, title.c_str(), w - 12, 5);
  const int lh = r.getLineHeight(SMALL_FONT_ID);
  int ty = y + (h - lh * static_cast<int>(lines.size())) / 2;
  for (const auto& line : lines) {
    r.drawText(SMALL_FONT_ID, x + (w - r.getTextWidth(SMALL_FONT_ID, line.c_str())) / 2, ty, line.c_str(), true);
    ty += lh;
  }
}

void header(const GfxRenderer& r, int page, int pages, int total) {
  r.drawText(UI_12_FONT_ID, kLeft, kTop + 6, "Books", true, EpdFontFamily::BOLD);
  char right[24] = "";
  if (pages > 1) {
    std::snprintf(right, sizeof(right), "%d / %d", page + 1, pages);
  } else if (total > 0) {
    std::snprintf(right, sizeof(right), "%d", total);
  }
  r.drawText(SMALL_FONT_ID, kLeft + kWidth - r.getTextWidth(SMALL_FONT_ID, right), kTop + 12, right, true);
}

// Caption under the shelves: the selected book's title and author.
void caption(const GfxRenderer& r, int y, int index) {
  dotted(r, kLeft, y, kWidth, true);
  const Book& b = kBooks[index];
  const std::string title = r.truncatedText(UI_12_FONT_ID, b.title, kWidth - 70);
  r.drawText(UI_12_FONT_ID, kLeft, y + 6, title.c_str(), true, EpdFontFamily::BOLD);
  char pct[16] = "";
  if (b.progress >= 100) {
    std::snprintf(pct, sizeof(pct), "Read");
  } else if (b.progress > 0) {
    std::snprintf(pct, sizeof(pct), "%u%%", b.progress);
  }
  if (pct[0]) {
    r.drawText(SMALL_FONT_ID, kLeft + kWidth - r.getTextWidth(SMALL_FONT_ID, pct), y + 12, pct, true);
  }
  if (b.author[0]) {
    const std::string author = r.truncatedText(SMALL_FONT_ID, b.author, kWidth);
    r.drawText(SMALL_FONT_ID, kLeft, y + 8 + r.getLineHeight(UI_12_FONT_ID), author.c_str(), true);
  }
}

void shelfLine(const GfxRenderer& r, int y) {
  r.fillRect(kLeft, y, kWidth, 2, true);
  r.drawLine(kLeft + 4, y + 3, kLeft + kWidth - 5, y + 3, true);  // thin shadow under the shelf
}

void drawA(const GfxRenderer& r, int total) {
  constexpr int kCols = 3;
  constexpr int kCoverW = 100;
  constexpr int kCoverH = 150;
  constexpr int kRows = 3;
  const int pages = (total + 8) / 9;
  const int page = total ? gSel / 9 : 0;
  header(r, page, pages, total);
  const int pitchX = kWidth / kCols;
  const int top = kTop + 38;
  const int rowH = 190;
  for (int row = 0; row < kRows; ++row) {
    const int shelfY = top + row * rowH + kCoverH + 8;
    shelfLine(r, shelfY);
    for (int col = 0; col < kCols; ++col) {
      const int i = page * 9 + row * kCols + col;
      if (i >= total) break;
      const int cx = kLeft + col * pitchX + (pitchX - kCoverW) / 2;
      const int cy = shelfY - kCoverH;
      if (i == gSel) selection(r, cx - 9, cy - 9, kCoverW + 18, kCoverH + 15);
      if (!drawCover(r, i, cx, cy, kCoverW, kCoverH, "a")) textCover(r, i, cx, cy, kCoverW, kCoverH);
      r.drawRect(cx, cy, kCoverW, kCoverH, 1, true);
      if (kBooks[i].progress >= 100) readMark(r, cx, cy, kCoverW);
      progressUnder(r, cx, shelfY, kCoverW, kBooks[i].progress);
    }
  }
  if (total) caption(r, top + kRows * rowH + 10, gSel);
}

void drawB(const GfxRenderer& r, int total) {
  constexpr int kCols = 8;
  constexpr int kSpineW = 46;
  constexpr int kSpineH = 168;
  constexpr int kRows = 3;
  const int pages = (total + 23) / 24;
  const int page = total ? gSel / 24 : 0;
  header(r, page, pages, total);
  const int pitchX = kWidth / kCols;
  const int top = kTop + 38;
  const int rowH = 190;
  for (int row = 0; row < kRows; ++row) {
    const int shelfY = top + row * rowH + kSpineH + 6;
    shelfLine(r, shelfY);
    for (int col = 0; col < kCols; ++col) {
      const int i = page * 24 + row * kCols + col;
      if (i >= total) break;
      const Book& b = kBooks[i];
      const int sx = kLeft + col * pitchX + (pitchX - kSpineW) / 2;
      // Slightly different spine heights, like real books.
      const int sh = kSpineH - (i * 7) % 3 * 8;
      const int sy = shelfY - sh;
      if (i == gSel) selection(r, sx - 4, sy - 8, kSpineW + 8, sh + 8);
      r.fillRect(sx, sy, kSpineW, sh, false);
      r.drawRect(sx, sy, kSpineW, sh, 1, true);
      r.drawLine(sx + 3, sy + 8, sx + kSpineW - 4, sy + 8, true);
      r.drawLine(sx + 3, sy + sh - 9, sx + kSpineW - 4, sy + sh - 9, true);
      const std::string t = r.truncatedText(SMALL_FONT_ID, b.title, sh - 30);
      const int tw = r.getTextWidth(SMALL_FONT_ID, t.c_str());
      const int th = r.getLineHeight(SMALL_FONT_ID);
      // Rotated 90° clockwise: text runs top to bottom, starting at y.
      r.drawTextRotated90CW(SMALL_FONT_ID, sx + (kSpineW - th) / 2, sy + 16 + tw, t.c_str(), true);
      if (b.progress >= 100) {
        readMark(r, sx, sy, kSpineW);
      } else if (b.progress > 0) {
        r.fillRect(sx + 1, shelfY - 3, (kSpineW - 2) * b.progress / 100, 3, true);
      }
    }
  }
  if (total) caption(r, top + kRows * rowH + 10, gSel);
}

void drawEmpty(const GfxRenderer& r) {
  header(r, 0, 1, 0);
  const int top = kTop + 38;
  const int rowH = 190;
  for (int row = 0; row < 3; ++row) shelfLine(r, top + row * rowH + (gB ? 174 : 158));
  const char* msg = "No books yet";
  const int y = top + rowH + 100;
  const int w = r.getTextWidth(UI_12_FONT_ID, msg);
  r.fillRect(kLeft + (kWidth - w) / 2 - 12, y - 6, w + 24, r.getLineHeight(UI_12_FONT_ID) + 12, false);
  r.drawText(UI_12_FONT_ID, kLeft + (kWidth - w) / 2, y, msg, true);
}

}  // namespace

Scene scene() { return gScene; }
bool optionB() { return gB; }
int books() { return gScene == Scene::Empty ? 0 : kCount; }

void begin(GfxRenderer& renderer) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", "/TTL/rack/mock.txt", file)) return;
  char buf[32] = {};
  const int n = file.read(buf, sizeof(buf) - 1);
  if (n <= 0) return;
  gB = buf[0] == 'B';
  gScene = std::strstr(buf, "empty") ? Scene::Empty : (std::strstr(buf, "page2") ? Scene::Page2 : Scene::Select);
  if (gScene == Scene::Page2) {
    gSel = gB ? 25 : 13;
  } else {
    gSel = gB ? 6 : 6;  // Dune, 62% read
  }
  ttl::ttlApplyScriptFont(renderer, "ta", "");
}

void move(const int dir) {
  const int n = books();
  if (n > 0) gSel = (gSel + n + dir) % n;
}

void draw(const GfxRenderer& renderer) {
  const int total = books();
  if (total == 0) {
    drawEmpty(renderer);
  } else if (gB) {
    drawB(renderer, total);
  } else {
    drawA(renderer, total);
  }
}

}  // namespace apps::rackmock
