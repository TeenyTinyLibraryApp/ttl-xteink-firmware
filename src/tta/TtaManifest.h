// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "tta/TtaVm.h"

// app.json (schema 1) -> validated, clamped values (pure, host-tested). Unknown fields are ignored;
// unknown permissions and non-page surfaces are rejected (MVP: surfaces.page only).
namespace tta {

// Permission bits (manifest "permissions"); also the HostImport::permission column.
enum Permission : uint16_t {
  kPermUi = 1u << 0,        // "ui"
  kPermInput = 1u << 1,     // "input": buttons reach tta_on_button
  kPermStore = 1u << 2,     // "store": store_get / store_set
  kPermInRead = 1u << 3,    // "in.read": In/ files
  kPermOutWrite = 1u << 4,  // "out.write": Out/ files
  kPermView = 1u << 5,      // "view": firmware list view + document open (host API v2)
  kPermStats = 1u << 6,     // "stats": stat_get + Out/stats.tsv kept by the engine (host API v3)
  kPermClock = 1u << 7,     // "clock": time_now (host API v3)
  kPermFetch = 1u << 8,     // "net.fetch": fetch runs into In/ + tta_on_fetch (host API v4)
};

struct Manifest {
  std::string id;
  std::string name;
  std::string version;
  std::string summary;  // "summary" (or "description"): one device line
  std::string icon;     // built-in icon name, e.g. "Recent"
  std::string entry;
  uint32_t build = 0;
  uint16_t minCore = 0;
  uint8_t abi = 1;
  uint16_t permissions = 0;
  bool hasModuleSha = false;
  bool backInApp = false;      // "back": "app" (core 8): short Back goes to the app as TTL_BTN_BACK
  bool badgeCount = false;     // "badge": "count": the tile badge is an unread count kept until changed
  bool feedApp = false;        // "feedApp": true: sources Home with Sync now, source header, next unread article
  uint8_t moduleSha[32] = {};  // optional "sha256": hash of the entry module
  VmLimits limits{};
};

enum class AppStatus : uint8_t { Ok, NeedsUpdate, TooBig };

bool parseManifest(std::string_view json, Manifest& out);
// 64 lowercase or uppercase hex digits -> 32 bytes.
bool parseHexDigest(std::string_view hex, uint8_t (&out)[32]);
// Whether an installed app may run on this core. systemBytes = size of everything in System/.
AppStatus appStatus(const Manifest& manifest, uint32_t systemBytes);

}  // namespace tta
