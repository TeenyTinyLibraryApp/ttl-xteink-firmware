// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Sync with the portal's app list (pure, host-tested): parse GET /api/device/apps, decide per app
// what to do, and build the report. The device side (HTTP, SD) is in ttl/TtlAppSync.
// The server list is the only authority: it reflects the user's taps, so nothing updates by itself.
namespace tta {

// One In/ file the portal keeps for an app (generic In delivery, core 5).
struct InFile {
  std::string name;
  uint32_t size = 0;
  std::string sha256;  // 64 hex digits
};

struct WantedApp {
  std::string id;
  bool uninstall = false;
  uint32_t build = 0;        // install: pinned build
  uint32_t size = 0;         // install: package bytes
  std::string sha256;        // install: 64 hex digits of the .tta
  bool installable = true;   // false: abi or min_core is newer than this core
  uint32_t serverBuild = 0;  // installed_build as the server last heard it (0 = none)
  bool hasIn = false;        // the portal sent "in" (an older portal does not: In/ is left alone)
  std::vector<InFile> in;    // at most kMaxInFiles valid rows
};

inline constexpr int32_t kNoTimezone = -100000;

// The portal's "updates" block (update alerts): the newest firmware and, per installed app, the newest
// build this core can run that is newer than the pinned one.
struct AppOffer {
  std::string id;
  uint32_t build = 0;
  uint32_t size = 0;
  std::string sha256;
  std::string version;
  std::string notes;
};
struct Updates {
  std::string firmwareVersion;
  std::string firmwareNotes;
  std::vector<AppOffer> apps;
};
// A build chosen on the device (Update in the alert) that the portal has not pinned yet.
struct AppPin {
  std::string id;
  uint32_t build = 0;
};
std::vector<AppPin> parsePins(std::string_view text);  // "id\tbuild" lines
std::string formatPins(const std::vector<AppPin>& pins);
// A pin newer than the portal's build installs the offered build; pins the portal caught up with, or that
// are no longer offered, are dropped. Returns true when `pins` changed.
bool applyPins(std::vector<WantedApp>& wanted, const Updates& updates, std::vector<AppPin>& pins);

// Entries of {"apps":[...]}. Bad rows (unsafe id, install without build/size/sha256 or over the package
// cap) are dropped; at most 2 * kMaxApps rows are kept. False only when the JSON itself is unusable.
// tzMinutes (optional): "tz_offset_min", the account's UTC offset, or kNoTimezone.
bool parseWantedApps(std::string_view json, std::vector<WantedApp>& out, int32_t* tzMinutes = nullptr,
                     Updates* updates = nullptr);

enum class SyncAction : uint8_t {
  Skip,       // already as asked
  Install,    // download the pinned build and install it
  Uninstall,  // park Out, remove the app
  Blocked,    // wanted, but this core cannot run it
};

// localBuild: build of the installed app (0 = not installed). appFolderExists: leftovers of a cut-short
// removal count, so a retry finishes them. removedHere: the user removed the app on the device (apps.tsv
// mark): never installed again by sync; the report tells the portal instead.
SyncAction planApp(const WantedApp& wanted, uint32_t localBuild, bool appFolderExists, bool removedHere = false);
// Whether the portal still asks for `id` to be installed (a removed mark is kept until it stops).
bool wantsInstall(const std::vector<WantedApp>& wanted, std::string_view id);

struct ReportApp {
  std::string id;
  uint32_t build = 0;    // 0 = not installed
  std::string error;     // short text, may be empty
  bool removed = false;  // removed on the device: the portal turns its install into an uninstall
};

// Whether the server's view of this app differs from the device, so a report is worth a request.
bool serverIsStale(const WantedApp& wanted, uint32_t localBuild, bool failed);

// {"apps":[{"id","build","error"?,"removed"?}]}; at most 32 rows, errors cut to 120 characters.
std::string buildReportJson(const std::vector<ReportApp>& apps);

// Portal URLs (server has no trailing slash). The download URL is built here, never taken from the
// list, so the device token only ever goes to the configured server.
std::string appListUrl(const std::string& server);
std::string appDownloadUrl(const std::string& server, const std::string& id, uint32_t build);
std::string appOutUrl(const std::string& server, const std::string& id, const std::string& name);
std::string appInUrl(const std::string& server, const std::string& id, const std::string& name);
std::string appReportUrl(const std::string& server);

// Where a downloaded package waits for the installer: /TTL/System/Apps/.dl/<id>.tta
std::string downloadPath(const std::string& id);

}  // namespace tta
