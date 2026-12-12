// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "tta/TtaDisplayList.h"
#include "tta/TtaRows.h"
#include "tta/TtaView.h"
#include "tta/TtaVm.h"

// X4 implementation of the Teeny Tiny Apps host API v3 ("ttl" imports; v1 rows first, then v2, v3). One instance per
// running app, passed to the VM as its user pointer. Draw calls go to `list`; values are cached here and written to the
// app's Out/state.json by flushValues() (main loop only). File calls reach only /TTL/System/Apps/<appId>/In (read) and
// /Out (read/write); every name passes isSafeFileName.
namespace tta {

struct HostState {
  struct Value {
    char key[16];
    int32_t value;
    bool dirty;
  };
  static constexpr size_t kMaxValues = 12;  // store_* keys (4 before host API v3)

  DisplayList list;
  std::string appId;
  std::string statePath;  // /TTL/System/Apps/<id>/Out/state.json
  int16_t width = 0;
  int16_t height = 0;
  bool exitRequested = false;
  bool backInApp = false;   // manifest "back": "app"
  bool badgeCount = false;  // manifest "badge": "count": badge_set keeps the count past today
  uint32_t changedAtMs = 0;
  ListView* view = nullptr;    // set by the activity; the "view_*" imports talk to it
  std::unique_ptr<Rows> rows;  // v3 rows view: allocated on the first rows_* call, freed with the app
  std::array<Value, kMaxValues> values{};
  uint8_t valueCount = 0;
};

const HostImport* hostImports(size_t& count);
bool hasDirtyValues(const HostState& state);
void flushValues(HostState& state);

}  // namespace tta
