// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Per-app device preferences in /TTL/System/Engine/apps.tsv: Home pin, One Sync, badge, Home widget and the
// "removed on this device" mark (fix A). Parse/format and the rules are pure (host-tested); load/save
// are in AppPrefsFile.cpp. A missing or bad file means defaults (no pins, sync on, no badge).
//   #ttl-apps-v1
//   <id>\t<pin 0|1..4>\t<sync 0|1>\t<badge 0..99>\t<badgeDay 0|day>\t<removed 0|1>[\t<widget 0|1>]
// (0.14.0 wrote six fields: a missing widget field reads as on.)
namespace apps {

inline constexpr uint8_t kMaxPins = 4;
inline constexpr size_t kMaxPrefs = 24;  // 16 installed + removed marks waiting for the portal

struct AppPref {
  char id[25] = {};
  uint8_t pin = 0;        // 0 = not on Home, 1..kMaxPins = Home order
  bool sync = true;       // In One Sync (net.fetch apps)
  bool removed = false;   // removed on the device; reported to the portal, never reinstalled by sync
  bool widget = true;     // Home widget (Settings > Teeny Tiny Library > Home screen)
  uint8_t badge = 0;      // unread count on the app's tiles
  uint16_t badgeDay = 0;  // 0 = shown until changed ("badge": "count"), else only on that local day
};
using AppPrefs = std::vector<AppPref>;

AppPrefs parsePrefs(std::string_view text);
std::string formatPrefs(const AppPrefs& prefs);

const AppPref* findPref(const AppPrefs& prefs, std::string_view id);
// The app's row, added with defaults when missing (nullptr for an unsafe id or a full table).
AppPref* prefOf(AppPrefs& prefs, std::string_view id);
// Badge to show today (`today` = local day number, 0 when the clock is unknown).
uint8_t shownBadge(const AppPref& pref, int32_t today);
// Sets the badge; persistent = "count" badge. Returns true when the row changed.
bool setBadge(AppPrefs& prefs, std::string_view id, int32_t value, bool persistent, int32_t today);
// Pins at the end of the Home order, or unpins and closes the gap. False when Home already has kMaxPins.
bool setPinned(AppPrefs& prefs, std::string_view id, bool pinned);
// Pinned ids in Home order.
std::vector<std::string> pinnedIds(const AppPrefs& prefs);
// Home dock order: the installed apps kept on Home (pin order), then the other installed apps in
// "installed" order; at most "max". Indexes into "installed".
std::vector<size_t> dockOrder(const AppPrefs& prefs, const std::vector<std::string_view>& installed, size_t max);
// Drops the app's row (uninstall) or turns it into a removed mark (device Remove).
void forgetApp(AppPrefs& prefs, std::string_view id, bool markRemoved);

// An app's Home widget file Out/_widget.txt (core 8): "<In/ file name>\t<source>\t<title>\n" (News and
// Blogs 2.2.2 / 1.2.2 on; older apps wrote "<In/ file name>\t<title>\n", read with an empty source, so the box shows no
// source line), or empty when there is nothing unread. The app writes it at fetch and exit, like its badge; Home only
// reads it. Home reads only the file's head, so a long title arrives cut: a letter cut in half is dropped.
inline constexpr const char* kWidgetFile = "_widget.txt";
struct WidgetLine {
  std::string_view doc;
  std::string_view source;  // empty from older apps
  std::string_view title;
};
bool parseWidgetLine(std::string_view text, WidgetLine& out);

// Device side (AppPrefsFile.cpp). Main loop only; the file is tiny and read whole.
AppPrefs loadPrefs();
bool savePrefs(const AppPrefs& prefs);

}  // namespace apps
