#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#ifndef TTA_ENABLED
#define TTA_ENABLED 0
#endif

#include "activities/ActivityManager.h"
#include "apps/AppPrefs.h"
#include "apps/AppTile.h"
#include "components/themes/BaseTheme.h"

// Home's TTL rows (TTL layer), built once when Home opens (prefs, <= 4 manifests and icons, <= 2 widget
// files); painting does no I/O. Order: the "Apps" menu row, then the bottom band: widgets (one unread
// article per app, Settings > Teeny Tiny Library > Home screen), then the dock (Teeny Tiny Library, then
// the pinned apps in pin order).
namespace apps {

enum class RowKind : uint8_t { Ttl, App, Apps, Widget };

struct HomeRow {
  RowKind kind = RowKind::Ttl;
  HomeMenuItem item = HomeMenuItem::NONE;
  uint8_t badge = 0;              // unread count on the tile / dock icon
  bool dot = false;               // an update waits (TTL: firmware, Apps: an app)
  const uint8_t* icon = nullptr;  // dock icon bitmap (drawIcon layout)
  char id[25] = {};               // app id (App, Widget)
  char doc[49] = {};              // In/ article file (Widget)
  char label[96] = {};            // menu label, dock name or widget title
};

inline constexpr size_t kMaxWidgets = 2;
inline constexpr size_t kMaxHomeRows = 2 + kMaxWidgets + kMaxPins;

struct HomeRows {
  std::array<HomeRow, kMaxHomeRows> rows{};
  uint8_t count = 0;
  uint8_t menuRows = 0;  // rows[0, menuRows) sit in the Home menu; the rest are the bottom band
  uint8_t widgets = 0;   // then this many widget rows, then the dock
  uint8_t icons[kMaxPins][128] = {};
};

void buildHomeRows(HomeRows& out);
const HomeRow* findRow(const HomeRows& rows, HomeMenuItem item);
void openRow(const HomeRow& row, ActivityManager& manager);
// The Home item that opens the installed app `appId` (its pin); false when it is not pinned.
bool homeItemOfApp(const std::string& appId, HomeMenuItem& item);
// Home item to land on when leaving a TTL screen by name (NONE when it is not one).
HomeMenuItem homeItemOfActivity(const std::string& activityName);
// Built-in icon for a manifest "icon" name (Blocks when unknown).
UIIcon builtinIcon(const char* name);

}  // namespace apps
