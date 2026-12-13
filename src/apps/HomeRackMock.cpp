// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

// UI MOCK ONLY (home3-rack-mock). See HomeRackMock.h.

#include "apps/HomeRackMock.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalStorage.h>

#include <algorithm>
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
bool gC = false;
bool gD = false;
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
  if (index == 7) title = "Franken-\nstein";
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

// ---- Option C: mixed bookshelf (spines, one face-out cover per shelf, flat stacks, a plant in leftover space).
enum class Slot : uint8_t { Spine, Face, Stack };

struct CSlot {
  uint8_t book;
  Slot kind;
};

struct CShelf {
  CSlot slots[10];
  uint8_t count;
};

// Mock layout of Raja's 28 books over 2 pages x 3 shelves, in visual left-to-right order.
constexpr CShelf kCShelves[6] = {
    {{{0, Slot::Spine}, {1, Slot::Spine}, {2, Slot::Spine}, {3, Slot::Spine}, {6, Slot::Face}, {4, Slot::Spine},
      {5, Slot::Spine}, {7, Slot::Spine}},
     8},
    {{{8, Slot::Spine}, {10, Slot::Spine}, {11, Slot::Spine}, {12, Slot::Spine}, {14, Slot::Face}, {9, Slot::Stack},
      {13, Slot::Stack}, {15, Slot::Stack}},
     8},
    {{{16, Slot::Spine}, {18, Slot::Spine}, {17, Slot::Stack}, {21, Slot::Stack}, {22, Slot::Stack}, {19, Slot::Spine},
      {20, Slot::Face}, {23, Slot::Spine}},
     8},
    {{{24, Slot::Spine}, {25, Slot::Face}, {26, Slot::Stack}, {27, Slot::Stack}}, 4},
    {{{0, Slot::Spine}}, 0},
    {{{0, Slot::Spine}}, 0},
};

constexpr int kCSpineW = 40;
constexpr int kCSpineH = 160;
constexpr int kCFaceW = 100;
constexpr int kCFaceH = 150;
constexpr int kCStackW = 160;
constexpr int kCStackH = 30;
constexpr int kCGap = 6;
constexpr int kCPlantW = 40;

int cSlotWidth(const Slot kind) {
  return kind == Slot::Spine ? kCSpineW : (kind == Slot::Face ? kCFaceW : kCStackW);
}

// A small line-art plant: pot, stem and four leaves.
void drawPlant(const GfxRenderer& r, int cx, int shelfY) {
  const int potTop = shelfY - 18;
  r.drawRect(cx - 12, potTop, 24, 18, 1, true);
  r.drawLine(cx - 14, potTop, cx + 13, potTop, true);
  r.drawLine(cx - 13, potTop + 1, cx + 12, potTop + 1, true);
  const int stemTop = potTop - 40;
  r.drawLine(cx, potTop, cx, stemTop + 6, true);
  // Leaves: pointed ovals drawn as two arcs each.
  const auto leaf = [&](int tipX, int tipY, int baseX, int baseY) {
    const int mx = (tipX + baseX) / 2;
    const int my = (tipY + baseY) / 2;
    r.drawLine(tipX, tipY, mx - 4, my - 3, true);
    r.drawLine(mx - 4, my - 3, baseX, baseY, true);
    r.drawLine(tipX, tipY, mx + 4, my + 3, true);
    r.drawLine(mx + 4, my + 3, baseX, baseY, true);
  };
  leaf(cx, stemTop, cx, stemTop + 20);          // top leaf
  leaf(cx - 17, stemTop + 8, cx, stemTop + 24);  // left leaf
  leaf(cx + 17, stemTop + 8, cx, stemTop + 24);  // right leaf
}

void drawCSpine(const GfxRenderer& r, int book, int x, int shelfY) {
  const Book& b = kBooks[book];
  const int sh = kCSpineH - (book * 7) % 3 * 8;
  const int sy = shelfY - sh;
  if (book == gSel) selection(r, x - 3, sy - 7, kCSpineW + 6, sh + 7);
  r.fillRect(x, sy, kCSpineW, sh, false);
  r.drawRect(x, sy, kCSpineW, sh, 1, true);
  r.drawLine(x + 3, sy + 8, x + kCSpineW - 4, sy + 8, true);
  r.drawLine(x + 3, sy + sh - 9, x + kCSpineW - 4, sy + sh - 9, true);
  const std::string t = r.truncatedText(SMALL_FONT_ID, b.title, sh - 30);
  const int tw = r.getTextWidth(SMALL_FONT_ID, t.c_str());
  const int th = r.getLineHeight(SMALL_FONT_ID);
  r.drawTextRotated90CW(SMALL_FONT_ID, x + (kCSpineW - th) / 2, sy + 16 + tw, t.c_str(), true);
  if (b.progress >= 100) {
    readMark(r, x, sy, kCSpineW);
  } else {
    progressUnder(r, x + 1, shelfY, kCSpineW - 2, b.progress);
  }
}

// Face-out cover standing on a small stand: a ledge line with two short feet.
void drawCFace(const GfxRenderer& r, int book, int x, int shelfY) {
  constexpr int kStand = 10;
  const int cy = shelfY - kStand - kCFaceH;
  if (book == gSel) selection(r, x - 7, cy - 7, kCFaceW + 14, kCFaceH + kStand + 7);
  if (!drawCover(r, book, x, cy, kCFaceW, kCFaceH, "a")) textCover(r, book, x, cy, kCFaceW, kCFaceH);
  r.drawRect(x, cy, kCFaceW, kCFaceH, 1, true);
  if (kBooks[book].progress >= 100) readMark(r, x, cy, kCFaceW);
  const int ledge = cy + kCFaceH;
  r.fillRect(x - 8, ledge, kCFaceW + 16, 3, true);  // stand ledge
  r.drawLine(x - 8, ledge + 3, x + 2, shelfY - 1, true);  // slanted feet
  r.drawLine(x + kCFaceW + 7, ledge + 3, x + kCFaceW - 3, shelfY - 1, true);
  progressUnder(r, x, shelfY, kCFaceW, kBooks[book].progress);
}

// One book lying flat in a stack; the title reads normally.
void drawCFlat(const GfxRenderer& r, int book, int x, int y) {
  const Book& b = kBooks[book];
  if (book == gSel) selection(r, x - 6, y - 5, kCStackW + 12, kCStackH + 10);
  // Stacked books touch, so the selected one shows the dotted background inside its frame.
  if (book == gSel) {
    r.fillRect(x, y, kCStackW, kCStackH, false);
    selection(r, x + 1, y + 1, kCStackW - 2, kCStackH - 2);
  } else {
    r.fillRect(x, y, kCStackW, kCStackH, false);
  }
  r.drawRect(x, y, kCStackW, kCStackH, 1, true);
  r.drawLine(x + 5, y + 1, x + 5, y + kCStackH - 2, true);  // spine edge of the lying book
  const int textX = x + 12;
  const std::string t = r.truncatedText(SMALL_FONT_ID, b.title, x + kCStackW - 8 - textX);
  r.drawText(SMALL_FONT_ID, textX, y + (kCStackH - r.getLineHeight(SMALL_FONT_ID)) / 2, t.c_str(), true);
  if (b.progress >= 100) {
    readMark(r, x, y, kCStackW);
  } else if (b.progress > 0) {
    r.fillRect(x + 1, y + kCStackH - 4, (kCStackW - 2) * b.progress / 100, 3, true);
  }
}

void drawC(const GfxRenderer& r) {
  constexpr int kRows = 3;
  // Page of the selected book.
  int selShelf = 0;
  for (int s = 0; s < 6; ++s)
    for (int k = 0; k < kCShelves[s].count; ++k)
      if (kCShelves[s].slots[k].book == gSel) selShelf = s;
  const int page = selShelf / kRows;
  int pages = 1;
  for (int s = 0; s < 6; ++s)
    if (kCShelves[s].count > 0) pages = s / kRows + 1;
  header(r, page, pages, kCount);
  const int top = kTop + 38;
  const int rowH = 190;
  for (int row = 0; row < kRows; ++row) {
    const CShelf& shelf = kCShelves[page * kRows + row];
    const int shelfY = top + row * rowH + kCSpineH + 6;
    shelfLine(r, shelfY);
    int x = kLeft + 4;
    for (int k = 0; k < shelf.count;) {
      const CSlot& slot = shelf.slots[k];
      if (slot.kind == Slot::Stack) {
        int n = 0;
        while (k + n < shelf.count && shelf.slots[k + n].kind == Slot::Stack) ++n;
        for (int j = 0; j < n; ++j) {
          drawCFlat(r, shelf.slots[k + j].book, x, shelfY - (n - j) * kCStackH);
        }
        x += kCStackW + kCGap;
        k += n;
        continue;
      }
      if (slot.kind == Slot::Face) {
        drawCFace(r, slot.book, x, shelfY);
      } else {
        drawCSpine(r, slot.book, x, shelfY);
      }
      x += cSlotWidth(slot.kind) + kCGap;
      ++k;
    }
    // Plant only in space too small for another book.
    const int left = kLeft + kWidth - 4 - x;
    if (shelf.count > 0 && left >= kCPlantW && left < kCStackW) drawPlant(r, x + left / 2, shelfY);
    if (shelf.count > 0 && left >= kCStackW) drawPlant(r, x + left / 2, shelfY);  // mock: no more books left
  }
  caption(r, top + kRows * rowH + 10, gSel);
}

// ---- Option D: illustrated bookshelf with 3D shelf bars, shelf group labels and solid-black selection.
struct DShelf {
  CSlot slots[10];
  uint8_t count;
  const char* label;
};

// Mock groups by portal folder: "All books" (no folder, 19), "English" (3), "Tamil" (6).
constexpr DShelf kDShelves[6] = {
    {{{0, Slot::Spine}, {1, Slot::Spine}, {3, Slot::Spine}, {6, Slot::Face}, {4, Slot::Spine}, {8, Slot::Spine},
      {10, Slot::Spine}},
     7,
     "All books"},
    {{{11, Slot::Spine}, {12, Slot::Spine}, {14, Slot::Face}, {9, Slot::Stack}, {15, Slot::Stack}, {17, Slot::Stack}},
     6,
     "All books"},
    {{{16, Slot::Spine}, {18, Slot::Spine}, {21, Slot::Stack}, {22, Slot::Stack}, {19, Slot::Spine}, {20, Slot::Face}},
     6,
     "All books"},
    {{{2, Slot::Spine}, {7, Slot::Face}, {13, Slot::Spine}}, 3, "English"},
    {{{23, Slot::Spine}, {5, Slot::Spine}, {24, Slot::Spine}, {25, Slot::Face}, {26, Slot::Stack}, {27, Slot::Stack}},
     6,
     "Tamil"},
    {{{0, Slot::Spine}}, 0, ""},
};

constexpr int kDSpineW = 42;
constexpr int kDSpineH = 150;
constexpr int kDFaceW = 100;
constexpr int kDFaceH = 150;
constexpr int kDStackW = 160;
constexpr int kDStackH = 30;
constexpr int kDGap = 6;
constexpr int kDBarTop = 4;    // light top face
constexpr int kDBarFront = 18; // dark front edge with the label

// Header: open-book icon + bold "Books", page "1 / 2" under the battery at the right.
void drawDHeader(const GfxRenderer& r, int page, int pages) {
  const int x = kLeft;
  const int y = kTop + 8;
  const int w = 13;
  const int h = 17;
  r.drawLine(x + w, y + 3, x + w, y + h, true);
  r.drawLine(x + w, y + 3, x + 2, y, true);
  r.drawLine(x + 2, y, x + 2, y + h - 3, true);
  r.drawLine(x + 2, y + h - 3, x + w, y + h, true);
  r.drawLine(x + w, y + 3, x + 2 * w - 2, y, true);
  r.drawLine(x + 2 * w - 2, y, x + 2 * w - 2, y + h - 3, true);
  r.drawLine(x + 2 * w - 2, y + h - 3, x + w, y + h, true);
  r.drawText(NOTOSANS_18_FONT_ID, x + 2 * w + 8, y - 6, "Books", true, EpdFontFamily::BOLD);
  char right[16];
  std::snprintf(right, sizeof(right), "%d / %d", page + 1, pages);
  r.drawText(SMALL_FONT_ID, kLeft + kWidth - r.getTextWidth(SMALL_FONT_ID, right), y + 24, right, true);
}

// Wooden shelf bar: light-grey top face, dark front edge with the group label, soft shadow below.
void drawDShelf(const GfxRenderer& r, int y, const char* label) {
  r.fillRectDither(kLeft, y, kWidth, kDBarTop, Color::LightGray);
  r.drawLine(kLeft, y, kLeft + kWidth - 1, y, true);
  const int front = y + kDBarTop;
  r.fillRect(kLeft, front, kWidth, kDBarFront, true);
  r.fillRectDither(kLeft, front + kDBarFront + 1, kWidth, 3, Color::LightGray);
  if (label && label[0]) {
    const int tw = r.getTextWidth(SMALL_FONT_ID, label);
    const int th = r.getLineHeight(SMALL_FONT_ID);
    r.drawText(SMALL_FONT_ID, kLeft + (kWidth - tw) / 2, front + (kDBarFront - th) / 2, label, false);
  }
}

// Short horizontal lines near the bottom of a spine.
void spineLines(const GfxRenderer& r, int x, int bottom, int w, bool white) {
  r.drawLine(x + 8, bottom - 14, x + w - 9, bottom - 14, !white);
  r.drawLine(x + 8, bottom - 9, x + w - 9, bottom - 9, !white);
}

void drawDSpine(const GfxRenderer& r, int book, int x, int shelfY) {
  const Book& b = kBooks[book];
  const int sh = kDSpineH - (book * 7) % 3 * 8;
  const int sy = shelfY - sh;
  const bool sel = book == gSel;
  r.fillRoundedRect(x, sy, kDSpineW, sh, 5, true, true, false, false, sel ? Color::Black : Color::White);
  r.drawRoundedRect(x, sy, kDSpineW, sh, 1, 5, true, true, false, false, true);
  if (!sel) r.fillRectDither(x + kDSpineW - 4, sy + 5, 3, sh - 6, Color::LightGray);  // depth edge
  const std::string t = r.truncatedText(UI_10_FONT_ID, b.title, sh - 40, EpdFontFamily::BOLD);
  const int tw = r.getTextWidth(UI_10_FONT_ID, t.c_str(), EpdFontFamily::BOLD);
  const int th = r.getLineHeight(UI_10_FONT_ID);
  r.drawTextRotated90CW(UI_10_FONT_ID, x + (kDSpineW - 3 - th) / 2, sy + 12 + tw, t.c_str(), !sel,
                        EpdFontFamily::BOLD);
  spineLines(r, x, sy + sh, kDSpineW, sel);
  if (b.progress >= 100) {
    readMark(r, x, sy, kDSpineW);
  } else if (b.progress > 0 && !sel) {
    r.fillRect(x + 1, shelfY - 3, (kDSpineW - 2) * b.progress / 100, 3, true);
  }
}

void drawDFace(const GfxRenderer& r, int book, int x, int shelfY) {
  const int cy = shelfY - kDFaceH;
  if (!drawCover(r, book, x, cy, kDFaceW, kDFaceH, "a")) textCover(r, book, x, cy, kDFaceW, kDFaceH);
  r.drawRect(x, cy, kDFaceW, kDFaceH, 1, true);
  if (book == gSel) {  // thick black frame outside the cover
    r.drawRect(x - 5, cy - 5, kDFaceW + 10, kDFaceH + 5, true);
    r.fillRect(x - 5, cy - 5, kDFaceW + 10, 5, true);
    r.fillRect(x - 5, cy - 5, 5, kDFaceH + 5, true);
    r.fillRect(x + kDFaceW, cy - 5, 5, kDFaceH + 5, true);
  }
  if (kBooks[book].progress >= 100) readMark(r, x, cy, kDFaceW);
}

void drawDFlat(const GfxRenderer& r, int book, int x, int y) {
  const Book& b = kBooks[book];
  const bool sel = book == gSel;
  r.fillRoundedRect(x, y, kDStackW, kDStackH, 5, sel ? Color::Black : Color::White);
  r.drawRoundedRect(x, y, kDStackW, kDStackH, 1, 5, true);
  r.drawLine(x + 7, y + 2, x + 7, y + kDStackH - 3, !sel);
  const int textX = x + 14;
  const std::string t = r.truncatedText(UI_10_FONT_ID, b.title, x + kDStackW - 8 - textX, EpdFontFamily::BOLD);
  r.drawText(UI_10_FONT_ID, textX, y + (kDStackH - r.getLineHeight(UI_10_FONT_ID)) / 2, t.c_str(), !sel,
             EpdFontFamily::BOLD);
  if (b.progress >= 100) readMark(r, x, y, kDStackW);
}

// Bottom block: big bold title, author, % with a small rounded progress bar.
void drawDCaption(const GfxRenderer& r, int y, int book) {
  const Book& b = kBooks[book];
  // Big titles in Noto Sans 18; Tamil titles use the UI font, which falls back to the Tamil SD font.
  const bool tamil = ttl::ttlNeedsTamilFont("", b.title);
  const int tf = tamil ? UI_12_FONT_ID : NOTOSANS_18_FONT_ID;
  const int ty = tamil ? y + 4 : y;
  const std::string title = r.truncatedText(tf, b.title, kWidth - 80, EpdFontFamily::BOLD);
  r.drawText(tf, kLeft, ty, title.c_str(), true, EpdFontFamily::BOLD);
  if (b.author[0]) {
    const std::string author = r.truncatedText(UI_10_FONT_ID, b.author, kWidth - 80);
    r.drawText(UI_10_FONT_ID, kLeft, y + r.getLineHeight(NOTOSANS_18_FONT_ID) + 2, author.c_str(), true);
  }
  char pct[8];
  std::snprintf(pct, sizeof(pct), "%u%%", b.progress);
  const int px = kLeft + kWidth - 60;
  r.drawText(UI_12_FONT_ID, kLeft + kWidth - r.getTextWidth(UI_12_FONT_ID, pct, EpdFontFamily::BOLD), y + 2, pct, true,
             EpdFontFamily::BOLD);
  const int by = y + 8 + r.getLineHeight(UI_12_FONT_ID);
  r.drawRoundedRect(px, by, 60, 8, 1, 4, true);
  if (b.progress > 0) r.fillRoundedRect(px + 1, by + 1, std::max(6, 58 * b.progress / 100), 6, 3, Color::Black);
}

void drawD(const GfxRenderer& r) {
  constexpr int kRows = 3;
  int selShelf = 0;
  for (int s = 0; s < 6; ++s)
    for (int k = 0; k < kDShelves[s].count; ++k)
      if (kDShelves[s].slots[k].book == gSel) selShelf = s;
  const int page = selShelf / kRows;
  int pages = 1;
  for (int s = 0; s < 6; ++s)
    if (kDShelves[s].count > 0) pages = s / kRows + 1;
  drawDHeader(r, page, pages);
  const int top = kTop + 52;
  const int rowH = 186;
  for (int row = 0; row < kRows; ++row) {
    const DShelf& shelf = kDShelves[page * kRows + row];
    const int shelfY = top + row * rowH + kDSpineH + 4;
    if (shelf.count > 0 || row == 0) drawDShelf(r, shelfY, shelf.label);
    int x = kLeft + 8;
    for (int k = 0; k < shelf.count;) {
      const CSlot& slot = shelf.slots[k];
      if (slot.kind == Slot::Stack) {
        int n = 0;
        while (k + n < shelf.count && shelf.slots[k + n].kind == Slot::Stack) ++n;
        for (int j = 0; j < n; ++j) drawDFlat(r, shelf.slots[k + j].book, x, shelfY - (n - j) * kDStackH);
        x += kDStackW + kDGap;
        k += n;
        continue;
      }
      if (slot.kind == Slot::Face) {
        drawDFace(r, slot.book, x, shelfY);
        x += kDFaceW + kDGap + 4;
      } else {
        drawDSpine(r, slot.book, x, shelfY);
        x += kDSpineW + kDGap;
      }
      ++k;
    }
    if (shelf.count > 0) {
      // progress on face-out covers: thin line on the shelf's top face
    }
  }
  drawDCaption(r, top + kRows * rowH + 8, gSel);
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
bool optionD() { return gD; }
int books() { return gScene == Scene::Empty ? 0 : kCount; }

void begin(GfxRenderer& renderer) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", "/TTL/rack/mock.txt", file)) return;
  char buf[32] = {};
  const int n = file.read(buf, sizeof(buf) - 1);
  if (n <= 0) return;
  gB = buf[0] == 'B';
  gC = buf[0] == 'C';
  gD = buf[0] == 'D';
  gScene = std::strstr(buf, "empty") ? Scene::Empty : (std::strstr(buf, "page2") ? Scene::Page2 : Scene::Select);
  if (gD) {
    gSel = std::strstr(buf, "stack") ? 21 : (gScene == Scene::Page2 ? 25 : 6);
  } else if (gC) {
    gSel = std::strstr(buf, "stack") ? 21 : (gScene == Scene::Page2 ? 25 : 6);
  } else if (gScene == Scene::Page2) {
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
  } else if (gD) {
    drawD(renderer);
  } else if (gC) {
    drawC(renderer);
  } else if (gB) {
    drawB(renderer, total);
  } else {
    drawA(renderer, total);
  }
}

}  // namespace apps::rackmock
