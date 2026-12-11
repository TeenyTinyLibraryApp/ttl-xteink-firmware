// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Per-app device preferences in /TTL/System/Engine/apps.tsv: Home pin, One Sync, badge, and the
// "removed on this device" mark (fix A). Parse/format and the rules are pure (host-tested); load/save
// are in AppPrefsFile.cpp. A missing or bad file means defaults (no pins, sync on, no badge).
//   #ttl-apps-v1
//   <id>\t<pin 0|1..4>\t<sync 0|1>\t<badge 0..99>\t<badgeDay 0|day>\t<removed 0|1>
namespace apps {

inline constexpr uint8_t kMaxPins = 4;
inline constexpr size_t kMaxPrefs = 24;  // 16 installed + removed marks waiting for the portal

struct AppPref {
  char id[25] = {};
  uint8_t pin = 0;        // 0 = not on Home, 1..kMaxPins = Home order
  bool sync = true;       // In One Sync (net.fetch apps)
  bool removed = false;   // removed on the device; reported to the portal, never reinstalled by sync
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
// Drops the app's row (uninstall) or turns it into a removed mark (device Remove).
void forgetApp(AppPrefs& prefs, std::string_view id, bool markRemoved);

// Device side (AppPrefsFile.cpp). Main loop only; the file is tiny and read whole.
AppPrefs loadPrefs();
bool savePrefs(const AppPrefs& prefs);

}  // namespace apps
