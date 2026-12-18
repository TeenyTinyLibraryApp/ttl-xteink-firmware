// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "apps/LibraryShelfLayout.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;

namespace library {
class LibraryIndexFile;
}

// The Library screen (TTL layer), left of Home's reading screen: the library index drawn as shelves, grouped by
// folder or author (a double press of Power switches, the choice is kept in /TTL/System/Engine/library-shelf.txt).
// Only the open page's titles, authors and progress are held; covers are drawn one at a time from the SD card.
namespace apps {

// Opens the library index, building it once when it is missing (with the theme's rebuilding popup).
bool openLibraryIndex(const GfxRenderer& renderer, library::LibraryIndexFile& index);

struct ShelfInput {
  int book = 0;               // front Left / Right: -1 previous book, 1 next book (carries on into the next rack)
  int rack = 0;               // side Up / Down: -1 rack above, 1 rack below
  bool confirm = false;       // front Select key
  bool powerTap = false;      // a short Power release the Library may claim
  bool powerSelects = false;  // a lone Power press means Select (shortPwrBtn = Confirm)
};

struct ShelfAction {
  bool redraw = false;
  bool open = false;  // open bookPath()
};

class LibraryShelf {
 public:
  LibraryShelf();
  ~LibraryShelf();
  LibraryShelf(const LibraryShelf&) = delete;
  LibraryShelf& operator=(const LibraryShelf&) = delete;

  void begin(GfxRenderer& renderer);
  ShelfAction handle(const ShelfInput& input, uint32_t now);
  // Touch: the book under (x, y) on the shelves (position in layout order), or -1.
  int bookAt(int x, int y, const Rect& content) const;
  // Touch: the Folder / Author / Genre tab under (x, y), or -1; selectTab opens that grouping.
  static int tabAt(int x, int y, const Rect& content);
  ShelfAction selectTab(int index, uint32_t now);
  // Selects the book at position; open also opens it.
  ShelfAction selectBook(int position, bool open);
  void draw(const GfxRenderer& renderer, const Rect& content) const;
  const std::string& bookPath() const { return openPath_; }

  // True once after a book was opened from the Library, so Home comes back to this screen.
  static bool takeReturn();

 private:
  struct Entry {
    uint16_t ordinal;
    uint16_t group;
    uint16_t folder;
    uint8_t titleLen;
    uint8_t rank;
  };
  struct PageBook {
    std::string title;
    std::string author;
    std::string folder;
    int8_t progress = -1;
  };
  static constexpr int kPerPage = 3;

  void load();
  void land(uint16_t ordinal);
  void cacheWindow();
  void cycleGroup();
  void setGroup(shelf::GroupBy by);  // re-racks by `by`, keeping the selected book
  bool readBook(uint16_t ordinal, std::string* title, std::string* author, std::string* path);
  void scrollToSelection();
  const std::string& labelOf(uint16_t group) const;
  const PageBook* pageBook(int position) const;

  GfxRenderer* renderer_ = nullptr;
  std::unique_ptr<library::LibraryIndexFile> index_;
  std::vector<Entry> entries_;
  std::vector<std::string> folderLabels_;  // folder mode: label of each group
  shelf::ShelfLayout layout_;
  shelf::GroupBy by_ = shelf::GroupBy::Folder;
  shelf::DoubleTap tap_;
  int sel_ = 0;
  int top_ = 0;  // first rack shown: the screen is one list of racks that scrolls
  int cachedTop_ = -1;
  int pageFirst_ = 0;
  std::vector<PageBook> pageBooks_;
  std::vector<std::pair<uint16_t, std::string>> groupLabels_;  // group -> label, for the racks shown
  std::array<std::string, kPerPage> faceThumbs_;
  std::string openPath_;
  uint32_t toastUntil_ = 0;
};

}  // namespace apps
