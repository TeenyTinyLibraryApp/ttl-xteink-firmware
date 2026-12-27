// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>

// TTL 0.20.0 single Home screen (pure, host-tested): the Continue Reading card plus seven entries.
// Focus runs over the card (when a book is shown) and the seven entries as one circular list.
namespace apps {

enum class HomeEntry : uint8_t { News, Blogs, Magazine, Library, BrowseFiles, Settings, Ttl };
inline constexpr int kHomeEntries = 7;

struct HomeRect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Focus positions: 0 = Continue Reading card when shown, then the entries in order.
inline int homeFocusCount(bool card) { return kHomeEntries + (card ? 1 : 0); }

// Next focus after moving dir (+1 down, -1 up), wrapping around at both ends.
inline int homeStepFocus(int focus, int count, int dir) {
  if (count <= 0) return 0;
  return ((focus + dir) % count + count) % count;
}

// Entry at a focus position, or -1 for the Continue Reading card.
inline int homeEntryAt(int focus, bool card) { return card ? focus - 1 : focus; }

// Regular X4: seven rows between top and bottom (equal heights).
inline HomeRect homeRowRect(int x, int width, int top, int bottom, int row) {
  const int h = (bottom - top) / kHomeEntries;
  return HomeRect{x, top + row * h, width, h};
}

// X4 Pro: 3 + 3 + 1 equal squares. Row 3 holds TTL centred.
struct HomeGrid {
  int side = 0;
  int gapX = 16;
  int gapY = 0;
  int left = 0;  // left edge of a full row of three
  int top = 0;
};

inline HomeGrid homeGrid(int screenWidth, int top, int bottom) {
  HomeGrid g;
  g.top = top;
  const int byWidth = (screenWidth - 40 - 2 * g.gapX) / 3;
  const int byHeight = (bottom - top - 24) / 3;
  g.side = byWidth < byHeight ? byWidth : byHeight;
  if (g.side > 150) g.side = 150;
  g.gapY = (bottom - top - 3 * g.side) / 2;
  if (g.gapY < 8) g.gapY = 8;
  g.left = (screenWidth - (3 * g.side + 2 * g.gapX)) / 2;
  return g;
}

inline HomeRect homeGridRect(const HomeGrid& g, int screenWidth, int entry) {
  const int row = entry / 3;
  const int col = entry % 3;
  if (entry == 6) return HomeRect{(screenWidth - g.side) / 2, g.top + 2 * (g.side + g.gapY), g.side, g.side};
  return HomeRect{g.left + col * (g.side + g.gapX), g.top + row * (g.side + g.gapY), g.side, g.side};
}

// Entry under (x, y) in the grid, or -1.
inline int homeGridHit(const HomeGrid& g, int screenWidth, int x, int y) {
  for (int e = 0; e < kHomeEntries; ++e) {
    if (homeGridRect(g, screenWidth, e).contains(x, y)) return e;
  }
  return -1;
}

// TTL Home actions, in screen order.
enum class TtlHomeAction : uint8_t { OneSync, FirmwareUpdate, AppUpdates, Rollback };
inline constexpr int kTtlHomeActions = 4;

// Sync job a TTL Home action starts, or 0 when the action opens the Rollback screen.
// Values match TtlSyncActivity::kJobSync (1), kJobUpdate (2) and kJobAppUpdate (5).
inline uint8_t ttlHomeActionJob(int action) {
  switch (static_cast<TtlHomeAction>(action)) {
    case TtlHomeAction::OneSync:
      return 1;
    case TtlHomeAction::FirmwareUpdate:
      return 2;
    case TtlHomeAction::AppUpdates:
      return 5;
    case TtlHomeAction::Rollback:
    default:
      return 0;
  }
}

}  // namespace apps
