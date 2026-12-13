#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#ifndef TTA_ENABLED
#define TTA_ENABLED 0
#endif

#include "activities/ActivityManager.h"
#include "apps/AppIconBits.h"
#include "apps/AppPrefs.h"

// Home's TTL rows (TTL layer), built once when Home opens (prefs, the installed apps' manifests and icons,
// <= 2 widget files); painting does no I/O. All rows sit in Home's bottom band: widgets (one unread
// article per app, Settings > Teeny Tiny Library > Home screen; drawn as boxes above the menu), then the
// dock at the bottom (Teeny Tiny Library, then
// the apps kept on Home in pin order, then the other installed apps by name, kDockApps at most).
namespace apps {

enum class RowKind : uint8_t { Ttl, App, Widget };

struct HomeRow {
  RowKind kind = RowKind::Ttl;
  HomeMenuItem item = HomeMenuItem::NONE;
  uint8_t progress = 0;           // widget: 1..99 = the article is part-read (shown top right), 0 = unread
  uint8_t badge = 0;              // unread count on the dock icon
  bool dot = false;               // an update waits (TTL: firmware, an app: that app)
  const uint8_t* icon = nullptr;  // dock icon (upright, apps/AppIconBits.h)
  char id[25] = {};               // app id (App, Widget)
  char doc[49] = {};              // In/ article file (Widget)
  char label[96] = {};            // dock name
  char source[49] = {};           // widget: the feed's source (news source or blog name)
  char title[320] = {};           // widget: the item's title
};

inline constexpr size_t kMaxWidgets = 2;
inline constexpr size_t kDockApps = 6;  // + Teeny Tiny Library = 7 boxes, the most a 480 px row holds
inline constexpr size_t kMaxHomeRows = kMaxWidgets + 1 + kDockApps;

struct HomeRows {
  std::array<HomeRow, kMaxHomeRows> rows{};
  uint8_t count = 0;
  uint8_t widgets = 0;  // rows[0, widgets) are widgets, the rest the dock
  uint8_t icons[kDockApps][kIconBytes] = {};
};

void buildHomeRows(HomeRows& out);
const HomeRow* findRow(const HomeRows& rows, HomeMenuItem item);
void openRow(const HomeRow& row, ActivityManager& manager);
// The Home item of the installed app `appId` (its dock icon); false when it has none.
bool homeItemOfApp(const std::string& appId, HomeMenuItem& item);
// Loads the Tamil UI fallback when a widget shows Tamil text (Home calls it once, after buildHomeRows).
void prepareHomeFonts(GfxRenderer& renderer, const HomeRows& rows);
// Home item to land on when leaving a TTL screen by name (NONE when it is not one).
HomeMenuItem homeItemOfActivity(const std::string& activityName);

}  // namespace apps
