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

struct WantedApp {
  std::string id;
  bool uninstall = false;
  uint32_t build = 0;        // install: pinned build
  uint32_t size = 0;         // install: package bytes
  std::string sha256;        // install: 64 hex digits of the .tta
  bool installable = true;   // false: abi or min_core is newer than this core
  uint32_t serverBuild = 0;  // installed_build as the server last heard it (0 = none)
};

// Entries of {"apps":[...]}. Bad rows (unsafe id, install without build/size/sha256 or over the package
// cap) are dropped; at most 2 * kMaxApps rows are kept. False only when the JSON itself is unusable.
bool parseWantedApps(std::string_view json, std::vector<WantedApp>& out);

enum class SyncAction : uint8_t {
  Skip,       // already as asked
  Install,    // download the pinned build and install it
  Uninstall,  // park Out, remove the app
  Blocked,    // wanted, but this core cannot run it
};

// localBuild: build of the installed app (0 = not installed). appFolderExists: leftovers of a cut-short
// removal count, so a retry finishes them.
SyncAction planApp(const WantedApp& wanted, uint32_t localBuild, bool appFolderExists);

struct ReportApp {
  std::string id;
  uint32_t build = 0;  // 0 = not installed
  std::string error;   // short text, may be empty
};

// Whether the server's view of this app differs from the device, so a report is worth a request.
bool serverIsStale(const WantedApp& wanted, uint32_t localBuild, bool failed);

// {"apps":[{"id","build","error"?}]}; at most 32 rows, errors cut to 120 characters.
std::string buildReportJson(const std::vector<ReportApp>& apps);

// Portal URLs (server has no trailing slash). The download URL is built here, never taken from the
// list, so the device token only ever goes to the configured server.
std::string appListUrl(const std::string& server);
std::string appDownloadUrl(const std::string& server, const std::string& id, uint32_t build);
std::string appOutUrl(const std::string& server, const std::string& id, const std::string& name);
std::string appReportUrl(const std::string& server);

// News mirror (N2): which files in the News app's In/ must be copied from /TTL/News and which are stale.
// A file is copied when it is missing or its size differs; present files the news index no longer lists go.
struct SizedFile {
  std::string name;
  uint64_t size = 0;
};
struct NewsMirrorPlan {
  std::vector<std::string> copy;
  std::vector<std::string> remove;
};
NewsMirrorPlan planNewsMirror(const std::vector<SizedFile>& wanted, const std::vector<SizedFile>& present);

// Where a downloaded package waits for the installer: /TTL/System/Apps/.dl/<id>.tta
std::string downloadPath(const std::string& id);

}  // namespace tta
