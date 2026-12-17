// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

// Teeny Tiny Apps: hard caps and SD layout rules (pure, host-tested). Apps live in
// /TTL/System/Apps/<id>/{System,In,Out}/; the manifest's memory request is clamped to these caps.
namespace tta {

inline constexpr uint32_t kMaxModuleBytes = 48 * 1024;   // app.wasm
inline constexpr uint32_t kMaxManifestBytes = 4 * 1024;  // app.json
inline constexpr uint32_t kMinLinearBytes = 4 * 1024;
inline constexpr uint32_t kMaxLinearBytes = 32 * 1024;
inline constexpr uint32_t kDefaultLinearBytes = 16 * 1024;
inline constexpr uint32_t kMinStackBytes = 1024;      // wasm3 value stack (the app's C stack is in linear memory)
inline constexpr uint32_t kMaxStackBytes = 3 * 1024;  // per export call
inline constexpr uint32_t kDefaultStackBytes = 2 * 1024;
inline constexpr uint32_t kVmOverheadBytes = 12 * 1024;     // wasm3 environment, runtime and code pages (estimate)
inline constexpr uint32_t kMaxVmBytes = 64 * 1024;          // module + linear + stack + overhead
inline constexpr uint32_t kVmHeapReserveBytes = 24 * 1024;  // free heap that must remain after the VM is loaded

// Free heap the VM needs on top of its module. The module is already read into RAM when this is checked
// (the free heap no longer includes it): counting it again made a fetch stage miss by about 3.5 KB.
constexpr uint32_t vmHeapBytes(const uint32_t linearBytes, const uint32_t stackBytes) {
  return linearBytes + stackBytes + kVmOverheadBytes + kVmHeapReserveBytes;
}
inline constexpr uint32_t kMaxAppBytes = 64 * 1024;  // everything in System/ (app.json, app.wasm, icon)
inline constexpr uint8_t kMaxApps = 16;
inline constexpr uint32_t kMaxPackageBytes = 64 * 1024;  // one .tta file
inline constexpr uint8_t kMaxPackageEntries = 4;
inline constexpr uint32_t kCallBudgetMs = 1000;  // watchdog per export call
// tta_init may rebuild an app's index from its files (every SD open counts against the watchdog), once per open.
inline constexpr uint32_t kInitBudgetMs = 4000;

// Host API v4 fetch runs ("net.fetch"): files stream from the portal to In/ through a .tmp file, never
// whole in RAM. Caps per file, per queue and per run; at most kMaxFetchStages tta_on_fetch calls.
inline constexpr uint32_t kMaxFetchFileBytes = 512 * 1024;
inline constexpr int kMaxFetchLines = 160;
inline constexpr uint32_t kMaxFetchRunBytes = 4 * 1024 * 1024;
inline constexpr int32_t kMaxFetchStages = 4;
inline constexpr const char* kFetchQueueFile = "_fetch.tsv";     // Out/: written by the app
inline constexpr const char* kFetchResultFile = "_fetched.tsv";  // Out/: "<name>\t<result>" per G line
inline constexpr const char* kDocIndexFile = "_index.tsv";       // Out/: a list-view app's own index
inline constexpr uint32_t kMaxOutFileBytes = 64 * 1024;
inline constexpr uint8_t kMaxOutFiles = 8;  // so Out/ stays <= 512 KB
// Generic In delivery (host API v3): files the portal keeps for one app, same caps as Out.
inline constexpr uint32_t kMaxInFileBytes = kMaxOutFileBytes;
inline constexpr uint8_t kMaxInFiles = kMaxOutFiles;
// Manifest minCore is compared with this (4 = v2 + view_refresh + next-unread, 5 = host API v3: engine
// counters, clock, rows view, badge, generic In/Out sync, 6 = net.fetch, 7 = icon.bin, "badge": "count",
// per-app badges and Home pins, 8 = "back": "app" (TTL_BTN_BACK) and the Home widget file Out/_widget.txt).
inline constexpr uint16_t kCoreBuild = 8;
inline constexpr uint32_t kIconBytes = 128;  // System/icon.bin: 32x32, 1 bit, MSB first, 0 = ink
inline constexpr uint8_t kAbi = 4;           // host API version; manifest abi must be <= this
inline constexpr const char* kAppsRoot = "/TTL/System/Apps/";
inline constexpr const char* kInboxDir = ".inbox";    // Apps/.inbox/*.tta: packages waiting to be installed
inline constexpr const char* kDownloadDir = ".dl";    // Apps/.dl/<id>.tta: a synced package on its way to the installer
inline constexpr const char* kSwapJournal = ".swap";  // Apps/.swap: id of the app whose install is in flight
inline constexpr const char* kPendingDir = ".pending";  // Apps/.pending/<id>/Out after an uninstall

// 0 means "not requested". The result is rounded up to 256 bytes and kept inside [lo, hi].
constexpr uint32_t clampBytes(const uint32_t requested, const uint32_t lo, const uint32_t hi, const uint32_t fallback) {
  const uint32_t value = requested == 0 ? fallback : std::min(std::max(requested, lo), hi);
  return (value + 255u) & ~255u;
}

// Folder name of an app: [a-z0-9-]{1,24}.
constexpr bool isSafeAppId(const std::string_view id) {
  if (id.empty() || id.size() > 24) return false;
  return std::all_of(id.begin(), id.end(),
                     [](const char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

// File name inside an app folder: [A-Za-z0-9._-]{1,48}, no leading dot (so no "." or "..").
constexpr bool isSafeFileName(const std::string_view name) {
  if (name.empty() || name.size() > 48 || name.front() == '.') return false;
  return std::all_of(name.begin(), name.end(), [](const char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
           c == '-';
  });
}

// Out/ files named "_..." stay on the device (fetch queue, results, a list index): never uploaded.
constexpr bool isLocalOutName(const std::string_view name) { return !name.empty() && name.front() == '_'; }

// "/TTL/System/Apps/<id>/<part>/<name>" (name may be empty). Callers validate id and name first.
inline std::string appPath(const std::string_view id, const std::string_view part, const std::string_view name = {}) {
  std::string path(kAppsRoot);
  path.append(id).append("/").append(part);
  if (!name.empty()) path.append("/").append(name);
  return path;
}

// "/TTL/System/Apps/.pending/<id>": Out/ parked here by an uninstall until a sync uploads it.
inline std::string pendingPath(const std::string_view id) {
  std::string path(kAppsRoot);
  path.append(kPendingDir).append("/").append(id);
  return path;
}

// An app's In/ file opened in the normal reader: "/TTL/System/Apps/<id>/In/<file>" -> {id, file}.
// Empty views for any other path, so the reader knows where Back goes.
struct DocRef {
  std::string_view appId;
  std::string_view file;
};
inline DocRef docOfInPath(std::string_view path) {
  const std::string_view root(kAppsRoot);
  if (path.size() <= root.size() || path.compare(0, root.size(), root) != 0) return {};
  path.remove_prefix(root.size());
  const size_t slash = path.find('/');
  if (slash == std::string_view::npos) return {};
  const std::string_view id = path.substr(0, slash);
  const std::string_view rest = path.substr(slash + 1);
  constexpr std::string_view kIn = "In/";
  if (rest.size() <= kIn.size() || rest.compare(0, kIn.size(), kIn) != 0) return {};
  const std::string_view file = rest.substr(kIn.size());
  if (!isSafeAppId(id) || !isSafeFileName(file)) return {};
  return {id, file};
}

// Out/ quota: one file <= kMaxOutFileBytes, at most kMaxOutFiles files (a new name counts as one more).
constexpr bool outWriteFits(const uint32_t newSize, const bool fileExists, const uint8_t fileCount) {
  return newSize <= kMaxOutFileBytes && (fileExists || fileCount < kMaxOutFiles);
}

}  // namespace tta
