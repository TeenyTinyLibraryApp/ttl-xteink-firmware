// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "apps/LibraryShelfLayout.h"

using namespace apps::shelf;

namespace {

constexpr ShelfMetrics kM{432, 30, 100, 140, 4, 18, 3};

int width(SlotKind kind) { return kind == SlotKind::Spine ? kM.spine : (kind == SlotKind::Face ? kM.face : kM.stack); }

std::vector<ShelfBook> books(const std::vector<uint16_t>& groups, uint8_t len = 10) {
  std::vector<ShelfBook> out;
  for (const auto g : groups) out.push_back(ShelfBook{g, len, kNotRecent});
  return out;
}

// Every book once; racks fit (with kGroupGap between groups); a rack holds one group (one face-out cover when the
// group has 3+ books) or, when shared, small groups (1-2 books) and no face.
void expectValid(const std::vector<ShelfBook>& in, const ShelfLayout& l) {
  ASSERT_EQ(l.order.size(), in.size());
  std::vector<uint16_t> sorted = l.order;
  std::sort(sorted.begin(), sorted.end());
  for (size_t i = 0; i < sorted.size(); ++i) EXPECT_EQ(sorted[i], i);  // every book exactly once
  const auto groupSize = [&](uint16_t g) {
    return std::count_if(in.begin(), in.end(), [g](const ShelfBook& b) { return b.group == g; });
  };
  size_t book = 0;
  for (const auto& s : l.shelves) {
    EXPECT_EQ(s.firstBook, book);
    int used = 0;
    int faces = 0;
    uint16_t books = 0;
    for (int k = 0; k < s.slotCount; ++k) {
      const ShelfSlot& slot = l.slots[s.firstSlot + k];
      EXPECT_EQ(slot.first, book + books);
      used += width(slot.kind) + (k > 0 ? kM.gap : 0);
      if (k > 0 && slot.group != l.slots[s.firstSlot + k - 1].group) used += kGroupGap;
      faces += slot.kind == SlotKind::Face;
      EXPECT_TRUE(slot.kind == SlotKind::Stack ? slot.count <= kM.stackMax : slot.count == 1);
      for (int m = 0; m < slot.count; ++m) EXPECT_EQ(in[l.order[slot.first + m]].group, slot.group);
      if (s.shared) {
        EXPECT_LE(groupSize(slot.group), 2);
      } else {
        EXPECT_EQ(slot.group, s.group);
      }
      books += slot.count;
    }
    EXPECT_LE(used, kM.width);
    EXPECT_EQ(faces, !s.shared && groupSize(s.group) > 2 ? 1 : 0);
    EXPECT_EQ(books, s.bookCount);
    book += books;
  }
}

}  // namespace

TEST(LibraryShelfGroup, CyclesFolderAuthorAndGenreWhenKnown) {
  EXPECT_EQ(nextGroupBy(GroupBy::Folder, false), GroupBy::Author);
  EXPECT_EQ(nextGroupBy(GroupBy::Author, false), GroupBy::Folder);
  EXPECT_EQ(nextGroupBy(GroupBy::Author, true), GroupBy::Genre);
  EXPECT_EQ(nextGroupBy(GroupBy::Genre, true), GroupBy::Folder);
}

TEST(LibraryShelfGroup, NamesRoundTrip) {
  for (const auto by : {GroupBy::Folder, GroupBy::Author, GroupBy::Genre}) {
    EXPECT_EQ(groupByFromName(groupByName(by)), by);
  }
  EXPECT_EQ(groupByFromName("junk"), GroupBy::Folder);
  EXPECT_EQ(groupByFromName(""), GroupBy::Folder);
  EXPECT_STREQ(groupByToast(GroupBy::Author), "By author");
}

TEST(LibraryShelfLayout, EmptyHasNoShelves) {
  ShelfLayout l;
  layoutShelves({}, kM, l);
  EXPECT_TRUE(l.shelves.empty());
  EXPECT_TRUE(l.order.empty());
  EXPECT_EQ(pageCount(0, 3), 1);  // the empty shelves still make one page
}

TEST(LibraryShelfLayout, SmallGroupsShareARack) {
  const auto in = books({0, 0, 0, 1, 2, 2, 3});
  ShelfLayout l;
  layoutShelves(in, kM, l);
  expectValid(in, l);
  ASSERT_EQ(l.shelves.size(), 2u);
  EXPECT_EQ(l.shelves[0].bookCount, 3);
  EXPECT_FALSE(l.shelves[0].shared);
  EXPECT_EQ(l.shelves[1].bookCount, 4);
  EXPECT_TRUE(l.shelves[1].shared);
}

TEST(LibraryShelfLayout, ManySmallGroupsFitTheirRacks) {
  std::vector<uint16_t> groups;
  for (uint16_t g = 0; g < 30; ++g) {
    groups.push_back(g);
    if (g % 2 == 0) groups.push_back(g);
  }
  const auto in = books(groups);
  ShelfLayout l;
  layoutShelves(in, kM, l);
  expectValid(in, l);
  EXPECT_GT(l.shelves.size(), 1u);
}

TEST(LibraryShelfLayout, RackJumpKeepsTheColumn) {
  const auto in = books(std::vector<uint16_t>(40, 0));
  ShelfLayout l;
  layoutShelves(in, kM, l);
  ASSERT_GT(l.shelves.size(), 2u);
  const int second = l.slots[l.shelves[0].firstSlot + 1].first;
  const int below = rackJump(l, second, 1);
  EXPECT_EQ(shelfOfPosition(l, below), 1);
  EXPECT_EQ(rackJump(l, l.slots[0].first, -1), l.slots[0].first);  // the top rack stays
  EXPECT_EQ(topAfterMove(0, 4, 3), 2);
  EXPECT_EQ(topAfterMove(2, 1, 3), 1);
  EXPECT_EQ(topAfterMove(1, 2, 3), 1);
}

TEST(LibraryShelfLayout, BigGroupWrapsOntoMoreShelves) {
  const auto in = books(std::vector<uint16_t>(40, 0));
  ShelfLayout l;
  layoutShelves(in, kM, l);
  expectValid(in, l);
  EXPECT_GT(l.shelves.size(), 1u);
  for (const auto& s : l.shelves) EXPECT_EQ(s.group, 0);
}

TEST(LibraryShelfLayout, FaceIsTheMostRecentBook) {
  auto in = books({0, 0, 0, 0, 0});
  in[3].recentRank = 2;
  in[1].recentRank = 0;
  ShelfLayout l;
  layoutShelves(in, kM, l);
  expectValid(in, l);
  const auto& s = l.shelves[0];
  for (int k = 0; k < s.slotCount; ++k) {
    const auto& slot = l.slots[s.firstSlot + k];
    if (slot.kind == SlotKind::Face) {
      EXPECT_EQ(l.order[slot.first], 1);
    }
  }
}

TEST(LibraryShelfLayout, LongTitlesLieFlatInSmallStacks) {
  auto in = books({0, 0, 0, 0, 0, 0}, 40);
  in[0].titleLen = 5;
  ShelfLayout l;
  layoutShelves(in, kM, l);
  expectValid(in, l);
  int stacked = 0;
  for (const auto& slot : l.slots) {
    if (slot.kind == SlotKind::Stack) stacked += slot.count;
  }
  EXPECT_GE(stacked, 4);  // the long titles not chosen as the face
}

TEST(LibraryShelfLayout, MixedLibraryStaysValid) {
  std::vector<ShelfBook> in;
  for (uint16_t i = 0; i < 120; ++i) {
    in.push_back(ShelfBook{static_cast<uint16_t>(i / 17), static_cast<uint8_t>((i * 13) % 50),
                           static_cast<uint8_t>(i % 11 == 0 ? i / 11 : kNotRecent)});
  }
  ShelfLayout l;
  layoutShelves(in, kM, l);
  expectValid(in, l);
}

TEST(LibraryShelfPaging, PageMath) {
  EXPECT_EQ(pageCount(1, 3), 1);
  EXPECT_EQ(pageCount(3, 3), 1);
  EXPECT_EQ(pageCount(4, 3), 2);
  const auto in = books({0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4});  // 3-book groups: one rack each
  ShelfLayout l;
  layoutShelves(in, kM, l);
  EXPECT_EQ(shelfOfPosition(l, 0), 0);
  EXPECT_EQ(shelfOfPosition(l, 12), 4);
  EXPECT_EQ(shelfOfPosition(l, 15), -1);
  EXPECT_EQ(pageOfPosition(l, 8, 3), 0);
  EXPECT_EQ(pageOfPosition(l, 9, 3), 1);
}

TEST(LibraryShelfPaging, StepWraps) {
  EXPECT_EQ(stepPosition(0, 5, 1), 1);
  EXPECT_EQ(stepPosition(4, 5, 1), 0);
  EXPECT_EQ(stepPosition(0, 5, -1), 4);
  EXPECT_EQ(stepPosition(0, 0, 1), 0);
}

TEST(LibraryShelfText, Utf8LengthCountsCodepoints) {
  EXPECT_EQ(utf8Length("abc", 3), 3);
  const std::string tamil = "\xE0\xAE\xA4\xE0\xAE\xAE";  // two Tamil letters
  EXPECT_EQ(utf8Length(tamil.data(), tamil.size()), 2);
}

TEST(LibraryShelfText, CleanTitleDropsSoftHyphens) {
  std::string t = "Franken\xC2\xADstein\n";
  cleanTitle(t);
  EXPECT_EQ(t, "Frankenstein");
}

TEST(LibraryShelfText, FolderLabels) {
  EXPECT_EQ(folderLabel(""), "Unsorted");
  EXPECT_EQ(folderLabel("/"), "Unsorted");
  EXPECT_EQ(folderLabel("/TTL"), "Unsorted");
  EXPECT_EQ(folderLabel("/TTL/Books"), "Unsorted");
  EXPECT_EQ(folderLabel("/TTL/Books/Tamil"), "Tamil");
  EXPECT_EQ(folderLabel("/My Books/Sci-Fi/"), "Sci-Fi");
}

TEST(LibraryShelfText, FolderRanksAToZUnsortedLast) {
  const std::vector<std::string> labels{"Unsorted", "tamil", "English", "Poems"};
  const auto rank = rankFolders(labels);
  EXPECT_EQ(rank[1], 2);
  EXPECT_EQ(rank[2], 0);
  EXPECT_EQ(rank[3], 1);
  EXPECT_EQ(rank[0], 3);
}

TEST(LibraryShelfTap, SingleAfterWindowDoubleInside) {
  DoubleTap tap;
  EXPECT_EQ(tap.update(1000, true), DoubleTap::Tap::None);
  EXPECT_TRUE(tap.pending());
  EXPECT_EQ(tap.update(1200, false), DoubleTap::Tap::None);
  EXPECT_EQ(tap.update(1300, true), DoubleTap::Tap::Double);
  EXPECT_FALSE(tap.pending());
  EXPECT_EQ(tap.update(2000, true), DoubleTap::Tap::None);
  EXPECT_EQ(tap.update(2001 + DoubleTap::kWindowMs, false), DoubleTap::Tap::Single);
  EXPECT_FALSE(tap.pending());
}
