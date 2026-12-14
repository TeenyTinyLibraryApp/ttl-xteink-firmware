// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

// Library screen (left of Home): pure shelf maths, host-tested. No SD, no renderer.
// Books arrive grouped (a group = one folder, author or, later, genre) and in reading order inside a group.
// layoutShelves() packs each group onto shelves: upright spines, long titles lying flat in small stacks, and
// one face-out cover per shelf (the book read most recently, else the shelf's first upright book).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace apps::shelf {

enum class GroupBy : uint8_t { Folder, Author, Genre };

// A group that shares a rack is given at least this much width so its label can be read.
inline constexpr int kMinRun = 108;

// Double press of Power cycles the arrangement. Genre joins once books carry a genre field.
GroupBy nextGroupBy(GroupBy current, bool hasGenre);
const char* groupByName(GroupBy by);        // "folder", "author", "genre" (the saved word)
GroupBy groupByFromName(const char* name);  // unknown -> Folder
const char* groupByToast(GroupBy by);       // "By folder" ...

inline constexpr uint8_t kNotRecent = 0xFF;

struct ShelfBook {
  uint16_t group;      // contiguous runs, already in display order
  uint8_t titleLen;    // characters (codepoints), capped at 255
  uint8_t recentRank;  // 0 = the book being read, 1.. older recents, kNotRecent otherwise
};

struct ShelfMetrics {
  int16_t width;      // usable shelf width
  int16_t spine;      // upright book
  int16_t face;       // face-out cover
  int16_t stack;      // flat book width
  int16_t gap;        // between slots
  uint8_t longTitle;  // titles longer than this lie flat
  uint8_t stackMax;   // flat books per stack
};

enum class SlotKind : uint8_t { Spine, Face, Stack };

struct ShelfSlot {
  uint16_t first;  // into ShelfLayout::order
  uint8_t count;   // 1, or 1..stackMax for a stack (top first)
  SlotKind kind;
  uint16_t group;  // the group (folder, author, genre) this slot's books belong to
};

struct Shelf {
  uint16_t group;
  uint16_t firstSlot;
  uint8_t slotCount;
  uint16_t firstBook;  // into ShelfLayout::order
  uint16_t bookCount;
  bool shared;     // holds several small groups (1-2 books each): labelled "Multiple ..."
};

struct ShelfLayout {
  std::vector<uint16_t> order;  // book indexes in selection order (left to right, stacks top to bottom)
  std::vector<ShelfSlot> slots;
  std::vector<Shelf> shelves;
};

void layoutShelves(const std::vector<ShelfBook>& books, const ShelfMetrics& metrics, ShelfLayout& out);

// A rack is shared by consecutive groups when a small group leaves room: the groups on one rack are told apart by
// ShelfSlot::group, and the screen labels each run above its books.
// Scrolling: the window of racks shown starts at a top rack that follows the selection.
int topAfterMove(int top, int rack, int visible);                // smallest scroll that shows the rack
int rackJump(const ShelfLayout& layout, int position, int dir);  // same slot column on the rack above (-1) / below (1)
// Paging (host tests): a fixed number of shelves per page.
int pageCount(size_t shelves, int perPage);
int shelfOfPosition(const ShelfLayout& layout, int position);  // position in order; -1 when out of range
int pageOfPosition(const ShelfLayout& layout, int position, int perPage);
int stepPosition(int position, int count, int dir);  // wraps

// Text helpers.
uint8_t utf8Length(const char* text, size_t bytes);  // codepoints, capped at 255
void cleanTitle(std::string& title);                 // drops soft hyphens and control characters
// Folder label from a book's directory: its last name, or "Unsorted" for the card root, /TTL and /TTL/Books.
std::string folderLabel(const std::string& directory);
// Group order for folder labels: named folders A-Z (case-insensitive), "Unsorted" last. Returns ranks.
std::vector<uint16_t> rankFolders(const std::vector<std::string>& labels);

// Double press of Power on the Library screen. A first release opens a short window; a second release inside it
// is a Double; when the window runs out the press counts as a Single (polled with release = false).
class DoubleTap {
 public:
  enum class Tap : uint8_t { None, Single, Double };
  static constexpr uint32_t kWindowMs = 350;
  Tap update(uint32_t now, bool released);
  bool pending() const { return pending_; }

 private:
  bool pending_ = false;
  uint32_t at_ = 0;
};

}  // namespace apps::shelf
