// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/LibraryShelfLayout.h"

#include <algorithm>
#include <cstring>

namespace apps::shelf {
namespace {

constexpr const char* kUnsorted = "Unsorted";

struct Draft {
  SlotKind kind;
  uint8_t count;
  uint16_t books[4];
  uint16_t group;
};
constexpr int kMinShare = 90;
  // a rack takes the next group only with at least this much room left

int slotWidth(const ShelfMetrics& m, const SlotKind kind) {
  return (kind == SlotKind::Spine ? m.spine : (kind == SlotKind::Face ? m.face : m.stack)) + m.gap;
}

bool isLong(const ShelfBook& book, const ShelfMetrics& m) { return book.titleLen > m.longTitle; }

// Adds books from `next` while they fit in `budget`; long titles join the open stack first.
void fill(const std::vector<ShelfBook>& books, const ShelfMetrics& m, const size_t end, size_t& next,
          std::vector<Draft>& drafts, int& used, const int budget) {
  const uint16_t group = books[next].group;
  while (next < end) {
    const bool flat = isLong(books[next], m);
    Draft* open = nullptr;
    for (auto& d : drafts) {
      if (d.kind == SlotKind::Stack && d.count < m.stackMax && d.group == group) open = &d;
    }
    if (flat && open) {
      open->books[open->count++] = static_cast<uint16_t>(next++);
      continue;
    }
    const SlotKind kind = flat ? SlotKind::Stack : SlotKind::Spine;
    const int need = slotWidth(m, kind);
    if (!drafts.empty() && used + need > budget) return;
    Draft d{kind, 1, {static_cast<uint16_t>(next), 0, 0, 0}, group};
    drafts.push_back(d);
    used += need;
    ++next;
  }
}

// The face-out book: the lowest recent rank on the shelf, else the first upright book, else the first book.
void pickFace(const std::vector<ShelfBook>& books, std::vector<Draft>& drafts, const ShelfMetrics& m, int& used) {
  int bestSlot = -1;
  int bestMember = 0;
  uint8_t bestRank = kNotRecent;
  for (size_t s = 0; s < drafts.size(); ++s) {
    for (int k = 0; k < drafts[s].count; ++k) {
      const uint8_t rank = books[drafts[s].books[k]].recentRank;
      if (rank < bestRank) {
        bestRank = rank;
        bestSlot = static_cast<int>(s);
        bestMember = k;
      }
    }
  }
  if (bestSlot < 0) {
    for (size_t s = 0; s < drafts.size() && bestSlot < 0; ++s) {
      if (drafts[s].kind == SlotKind::Spine) bestSlot = static_cast<int>(s);
    }
    if (bestSlot < 0) bestSlot = 0;
    bestMember = 0;
  }
  Draft& from = drafts[bestSlot];
  Draft face{SlotKind::Face, 1, {from.books[bestMember], 0, 0, 0}, from.group};
  if (from.kind == SlotKind::Spine || from.count == 1) {
    used -= slotWidth(m, from.kind);
    from = face;
  } else {
    for (int k = bestMember; k + 1 < from.count; ++k) from.books[k] = from.books[k + 1];
    --from.count;
    drafts.insert(drafts.begin() + bestSlot, face);
  }
  used += slotWidth(m, SlotKind::Face);
}

void emit(const std::vector<Draft>& drafts, const uint16_t group, ShelfLayout& out) {
  Shelf shelf{group, static_cast<uint16_t>(out.slots.size()), 0, static_cast<uint16_t>(out.order.size()), 0};
  for (const Draft& d : drafts) {
    out.slots.push_back(ShelfSlot{static_cast<uint16_t>(out.order.size()), d.count, d.kind, d.group});
    for (int k = 0; k < d.count; ++k) out.order.push_back(d.books[k]);
    ++shelf.slotCount;
    shelf.bookCount = static_cast<uint16_t>(shelf.bookCount + d.count);
  }
  out.shelves.push_back(shelf);
}

}  // namespace

GroupBy nextGroupBy(const GroupBy current, const bool hasGenre) {
  switch (current) {
    case GroupBy::Folder:
      return GroupBy::Author;
    case GroupBy::Author:
      return hasGenre ? GroupBy::Genre : GroupBy::Folder;
    case GroupBy::Genre:
      break;
  }
  return GroupBy::Folder;
}

const char* groupByName(const GroupBy by) {
  return by == GroupBy::Author ? "author" : (by == GroupBy::Genre ? "genre" : "folder");
}

GroupBy groupByFromName(const char* name) {
  if (name && std::strncmp(name, "author", 6) == 0) return GroupBy::Author;
  if (name && std::strncmp(name, "genre", 5) == 0) return GroupBy::Genre;
  return GroupBy::Folder;
}

const char* groupByToast(const GroupBy by) {
  return by == GroupBy::Author ? "By author" : (by == GroupBy::Genre ? "By genre" : "By folder");
}

namespace {

size_t groupsOn(const std::vector<Draft>& drafts) {
  size_t groups = 0;
  uint16_t last = 0;
  for (size_t i = 0; i < drafts.size(); ++i) {
    if (i == 0 || drafts[i].group != last) ++groups;
    last = drafts[i].group;
  }
  return groups;
}

bool hasRecent(const std::vector<ShelfBook>& books, const std::vector<Draft>& drafts) {
  for (const Draft& d : drafts) {
    for (int k = 0; k < d.count; ++k) {
      if (books[d.books[k]].recentRank != kNotRecent) return true;
    }
  }
  return false;
}

}  // namespace

// Groups are packed onto racks in order. A rack that holds one group gets its face-out cover; the tail of a group
// stays open so the next group can share the rack (not when the rack holds the book being read: it keeps its cover).
void layoutShelves(const std::vector<ShelfBook>& books, const ShelfMetrics& m, ShelfLayout& out) {
  out.order.clear();
  out.slots.clear();
  out.shelves.clear();
  out.order.reserve(books.size());
  std::vector<Draft> drafts;  // the open rack
  int used = 0;
  int runStart = 0;  // where the group now being filled begins on the open rack
  const auto close = [&]() {
    if (drafts.empty()) return;
    if (groupsOn(drafts) == 1) pickFace(books, drafts, m, used);
    emit(drafts, drafts.front().group, out);
    drafts.clear();
    used = 0;
  };
  size_t start = 0;
  while (start < books.size()) {
    size_t end = start;
    while (end < books.size() && books[end].group == books[start].group) ++end;
    size_t next = start;
    if (!drafts.empty() && (m.width - used < kMinShare || (groupsOn(drafts) == 1 && hasRecent(books, drafts)))) close();
    while (next < end) {
      if (!drafts.empty()) {  // share the open rack; the group before keeps room for its label
        if (next == start) {
          used = std::max(used, runStart + kMinRun);
          runStart = used;
        }
        fill(books, m, end, next, drafts, used, m.width);
        if (next < end) close();
        continue;
      }
      // Room for the face-out cover is kept back while filling, then the slack it leaves is refilled.
      runStart = 0;
      fill(books, m, end, next, drafts, used, m.width - slotWidth(m, SlotKind::Face));
      if (next < end) {
        pickFace(books, drafts, m, used);
        fill(books, m, end, next, drafts, used, m.width);
        emit(drafts, books[start].group, out);
        drafts.clear();
        used = 0;
      }
    }
    start = end;
  }
  close();
}

int topAfterMove(const int top, const int rack, const int visible) {
  if (rack < top) return rack;
  if (rack >= top + visible) return rack - visible + 1;
  return top;
}

int rackJump(const ShelfLayout& layout, const int position, const int dir) {
  const int rack = shelfOfPosition(layout, position);
  if (rack < 0) return position;
  const int target = rack + dir;
  if (target < 0 || target >= static_cast<int>(layout.shelves.size())) return position;
  const Shelf& from = layout.shelves[rack];
  int column = 0;
  for (int k = 0; k < from.slotCount; ++k) {
    const ShelfSlot& slot = layout.slots[from.firstSlot + k];
    if (position >= slot.first && position < slot.first + slot.count) column = k;
  }
  const Shelf& to = layout.shelves[target];
  return layout.slots[to.firstSlot + std::min<int>(column, to.slotCount - 1)].first;
}

int pageCount(const size_t shelves, const int perPage) {
  if (perPage <= 0 || shelves == 0) return 1;
  return static_cast<int>((shelves + static_cast<size_t>(perPage) - 1) / static_cast<size_t>(perPage));
}

int shelfOfPosition(const ShelfLayout& layout, const int position) {
  if (position < 0 || static_cast<size_t>(position) >= layout.order.size()) return -1;
  const auto it = std::upper_bound(layout.shelves.begin(), layout.shelves.end(), position,
                                   [](const int pos, const Shelf& s) { return pos < s.firstBook; });
  return static_cast<int>(it - layout.shelves.begin()) - 1;
}

int pageOfPosition(const ShelfLayout& layout, const int position, const int perPage) {
  const int shelf = shelfOfPosition(layout, position);
  return shelf < 0 || perPage <= 0 ? 0 : shelf / perPage;
}

int stepPosition(const int position, const int count, const int dir) {
  if (count <= 0) return 0;
  return ((position + dir) % count + count) % count;
}

uint8_t utf8Length(const char* text, const size_t bytes) {
  unsigned count = 0;
  for (size_t i = 0; i < bytes && count < 255; ++i) {
    if ((static_cast<uint8_t>(text[i]) & 0xC0) != 0x80) ++count;
  }
  return static_cast<uint8_t>(count);
}

void cleanTitle(std::string& title) {
  std::string out;
  out.reserve(title.size());
  for (size_t i = 0; i < title.size(); ++i) {
    const auto c = static_cast<uint8_t>(title[i]);
    if (c == 0xC2 && i + 1 < title.size() && static_cast<uint8_t>(title[i + 1]) == 0xAD) {
      ++i;  // U+00AD soft hyphen: invisible in a title, a broken glyph on the panel
      continue;
    }
    if (c < 0x20) {
      if (!out.empty() && out.back() != ' ') out.push_back(' ');
      continue;
    }
    out.push_back(title[i]);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  title.swap(out);
}

std::string folderLabel(const std::string& directory) {
  std::string dir = directory;
  while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
  if (dir.empty() || dir == "/" || dir == "/TTL" || dir == "/TTL/Books") return kUnsorted;
  const size_t slash = dir.rfind('/');
  return slash == std::string::npos ? dir : dir.substr(slash + 1);
}

std::vector<uint16_t> rankFolders(const std::vector<std::string>& labels) {
  std::vector<uint16_t> index(labels.size());
  for (size_t i = 0; i < index.size(); ++i) index[i] = static_cast<uint16_t>(i);
  const auto lower = [](std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](const char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); });
    return s;
  };
  std::stable_sort(index.begin(), index.end(), [&](const uint16_t a, const uint16_t b) {
    const bool ua = labels[a] == kUnsorted;
    const bool ub = labels[b] == kUnsorted;
    if (ua != ub) return ub;
    return lower(labels[a]) < lower(labels[b]);
  });
  std::vector<uint16_t> rank(labels.size());
  for (size_t r = 0; r < index.size(); ++r) rank[index[r]] = static_cast<uint16_t>(r);
  return rank;
}

DoubleTap::Tap DoubleTap::update(const uint32_t now, const bool released) {
  if (pending_ && now - at_ > kWindowMs) {
    pending_ = released;
    at_ = now;
    return Tap::Single;
  }
  if (!released) return Tap::None;
  if (pending_) {
    pending_ = false;
    return Tap::Double;
  }
  pending_ = true;
  at_ = now;
  return Tap::None;
}

}  // namespace apps::shelf
