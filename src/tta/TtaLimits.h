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
inline constexpr uint32_t kMinStackBytes = 1024;  // wasm3 value stack (the app's C stack is in linear memory)
inline constexpr uint32_t kMaxStackBytes = 8 * 1024;
inline constexpr uint32_t kDefaultStackBytes = 2 * 1024;
inline constexpr uint32_t kVmOverheadBytes = 12 * 1024;  // wasm3 environment, runtime and code pages (estimate)
inline constexpr const char* kAppsRoot = "/TTL/System/Apps/";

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

// "/TTL/System/Apps/<id>/<part>/<name>" (name may be empty). Callers validate id and name first.
inline std::string appPath(const std::string_view id, const std::string_view part, const std::string_view name = {}) {
  std::string path(kAppsRoot);
  path.append(id).append("/").append(part);
  if (!name.empty()) path.append("/").append(name);
  return path;
}

}  // namespace tta
