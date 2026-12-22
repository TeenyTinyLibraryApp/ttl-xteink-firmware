// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Per-app device preferences in /TTL/System/Engine/apps.tsv: One Sync, badge, Home widget and the
// "removed on this device" mark (fix A). Parse/format and the rules are pure (host-tested); load/save
// are in AppPrefsFile.cpp. A missing or bad file means defaults (sync on, no badge).
//   #ttl-apps-v1
//   <id>\t<pin>\t<sync 0|1>\t<badge 0..99>\t<badgeDay 0|day>\t<removed 0|1>[\t<widget 0|1>]
// (0.14.0 wrote six fields: a missing widget field reads as on. The Home pin column of 0.14-0.17 stays in the
// layout so older firmware still reads the file; 0.18.0 has no dock, so it is ignored and written as 0.)
namespace apps {

inline constexpr size_t kMaxPrefs = 24;  // 16 installed + removed marks waiting for the portal

struct AppPref {
  char id[25] = {};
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
// Drops the app's row (uninstall) or turns it into a removed mark (device Remove).
void forgetApp(AppPrefs& prefs, std::string_view id, bool markRemoved);

struct FetchAppCandidate {
  std::string id;
  bool canFetch = false;
};
// Installed "net.fetch" apps enabled in One Sync (default on when absent from prefs; skipped when removed).
std::vector<std::string> oneSyncFetchApps(const std::vector<FetchAppCandidate>& installed, const AppPrefs& prefs);

// An app's Home widget file Out/_widget.txt (core 8): "<In/ file name>\t<source>\t<title>[\t<progress 0..100>]\n"
// (News 2.3.0 / Blogs 1.3.0 add the progress of the part-read article they continue, 0 = a pick; 2.2.2 / 1.2.2 wrote
// three fields; older apps wrote "<In/ file name>\t<title>\n", read with an empty source, so the box shows no source
// line), or empty when there is nothing to show. The app writes it at fetch and exit, like its badge; Home only
// reads it. Home reads only the file's head, so a long title arrives cut: a letter cut in half is dropped.
inline constexpr const char* kWidgetFile = "_widget.txt";
struct WidgetLine {
  std::string_view doc;
  std::string_view source;  // empty from older apps
  std::string_view title;
  uint8_t progress = 0;  // 1..99 = part-read; 0 = unread, finished or not given
};
bool parseWidgetLine(std::string_view text, WidgetLine& out);

// Device side (AppPrefsFile.cpp). Main loop only; the file is tiny and read whole.
AppPrefs loadPrefs();
bool savePrefs(const AppPrefs& prefs);

}  // namespace apps
