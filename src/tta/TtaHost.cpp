// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaHost.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string_view>

#include "apps/AppValues.h"
#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlSyncLog.h"

namespace tta {
namespace {

HostState& stateOf(const HostCall& call) { return *static_cast<HostState*>(call.user); }

// Records one draw op; the text is (ptr, len) in app memory.
int32_t record(HostCall& call, const DrawOp op, const int32_t x, const int32_t y, const int32_t ptr,
               const int32_t len) {
  const char* text = call.span(ptr, len);
  if (!text) return -1;
  return stateOf(call).list.add(op, x, y, text, static_cast<size_t>(len)) ? 0 : -1;
}

// Key text -> cached slot (loaded from state.json on first use). nullptr traps the app.
HostState::Value* valueSlot(HostCall& call, const int32_t ptr, const int32_t len, const int32_t fallback) {
  const char* key = call.span(ptr, len);
  if (!key) return nullptr;
  HostState& state = stateOf(call);
  const std::string_view name(key, static_cast<size_t>(len));
  if (name.empty() || name.size() >= sizeof(HostState::Value::key)) {
    call.trap = true;
    return nullptr;
  }
  const auto end = state.values.begin() + state.valueCount;
  const auto it = std::find_if(state.values.begin(), end, [&name](const HostState::Value& v) { return name == v.key; });
  if (it != end) return &*it;
  if (state.valueCount >= HostState::kMaxValues) {
    call.trap = true;
    return nullptr;
  }
  HostState::Value& slot = state.values[state.valueCount++];
  std::memcpy(slot.key, name.data(), name.size());
  slot.key[name.size()] = '\0';
  slot.value =
      static_cast<int32_t>(apps::loadValue(state.statePath.c_str(), slot.key, static_cast<uint32_t>(fallback)));
  slot.dirty = false;
  return &slot;
}

// cppcheck-suppress constParameterCallback ; must match HostFn
int32_t uiClear(HostCall& call, const int32_t*) {
  stateOf(call).list.clear();
  return 0;
}
int32_t uiHeader(HostCall& call, const int32_t* a) { return record(call, DrawOp::Header, 0, 0, a[0], a[1]); }
int32_t uiText(HostCall& call, const int32_t* a) { return record(call, DrawOp::Text, a[0], a[1], a[2], a[3]); }
int32_t uiBigText(HostCall& call, const int32_t* a) { return record(call, DrawOp::BigText, 0, a[0], a[1], a[2]); }
int32_t uiHints(HostCall& call, const int32_t* a) { return record(call, DrawOp::Hints, 0, 0, a[0], a[1]); }
// cppcheck-suppress constParameterCallback ; must match HostFn
int32_t uiSize(HostCall& call, const int32_t* a) { return a[0] ? stateOf(call).height : stateOf(call).width; }

int32_t storeGet(HostCall& call, const int32_t* a) {
  const HostState::Value* slot = valueSlot(call, a[0], a[1], a[2]);
  return slot ? slot->value : 0;
}

int32_t storeSet(HostCall& call, const int32_t* a) {
  HostState::Value* slot = valueSlot(call, a[0], a[1], a[2]);
  if (!slot) return -1;
  if (slot->value != a[2]) {
    slot->value = a[2];
    slot->dirty = true;
    stateOf(call).changedAtMs = millis();
  }
  return 0;
}

int32_t nowMs(HostCall&, const int32_t*) { return static_cast<int32_t>(millis()); }

int32_t log(HostCall& call, const int32_t* a) {
  const char* text = call.span(a[0], a[1]);
  if (!text) return -1;
  LOG_INF("TTA", "app: %.*s", static_cast<int>(std::min<int32_t>(a[1], 96)), text);
  return 0;
}

// File name (ptr, len) -> path inside this app's `part` folder; empty when the name is not allowed.
std::string partPath(HostCall& call, const char* part, const int32_t ptr, const int32_t len) {
  const char* name = call.span(ptr, len);
  if (!name) return {};
  const std::string_view file(name, static_cast<size_t>(len));
  return isSafeFileName(file) ? appPath(stateOf(call).appId, part, file) : std::string();
}

// size(name) -> bytes, or -1 when missing.
int32_t fileSize(HostCall& call, const char* part, const int32_t* a) {
  const std::string path = partPath(call, part, a[0], a[1]);
  HalFile file;
  if (path.empty() || !Storage.openFileForRead("TTA", path, file)) return -1;
  return static_cast<int32_t>(file.size());
}

// read(name, offset, buf, len) -> bytes read, or -1.
int32_t fileRead(HostCall& call, const char* part, const int32_t* a) {
  const std::string path = partPath(call, part, a[0], a[1]);
  uint8_t* buffer = call.bytes(a[3], a[4]);
  HalFile file;
  if (path.empty() || !buffer || a[2] < 0 || !Storage.openFileForRead("TTA", path, file) ||
      !file.seekSet(static_cast<size_t>(a[2]))) {
    return -1;
  }
  return file.read(buffer, static_cast<size_t>(a[4]));
}

int32_t inSize(HostCall& call, const int32_t* a) { return fileSize(call, "In", a); }
int32_t inRead(HostCall& call, const int32_t* a) { return fileRead(call, "In", a); }
int32_t outSize(HostCall& call, const int32_t* a) { return fileSize(call, "Out", a); }
int32_t outRead(HostCall& call, const int32_t* a) { return fileRead(call, "Out", a); }

// out_write(name, data, len, append) -> 0, or -1 (bad name, quota, SD error).
int32_t outWrite(HostCall& call, const int32_t* a) {
  const std::string path = partPath(call, "Out", a[0], a[1]);
  const uint8_t* data = call.bytes(a[2], a[3]);
  if (path.empty() || !data) return -1;
  const int32_t existing = fileSize(call, "Out", a);
  const uint32_t newSize = static_cast<uint32_t>(a[3]) + (a[4] && existing > 0 ? static_cast<uint32_t>(existing) : 0);
  if (!outWriteFits(newSize, existing >= 0, outFileCount(stateOf(call).appId))) return -1;
  HalFile file = Storage.open(path.c_str(), O_RDWR | O_CREAT | (a[4] ? 0 : O_TRUNC));
  if (!file || (a[4] && !file.seekSet(file.size()))) return -1;
  return file.write(data, static_cast<size_t>(a[3])) == static_cast<size_t>(a[3]) ? 0 : -1;
}

int32_t outRemove(HostCall& call, const int32_t* a) {
  const std::string path = partPath(call, "Out", a[0], a[1]);
  return !path.empty() && Storage.remove(path.c_str()) ? 0 : -1;
}

// Host API v3: engine counters, clock, badge, rows view.
int32_t statGet(HostCall&, const int32_t* a) { return engine::stat(a[0], a[1]); }
int32_t timeNow(HostCall&, const int32_t* a) { return engine::timeNow(a[0]); }
// cppcheck-suppress constParameterCallback ; must match HostFn
int32_t badgeSet(HostCall& call, const int32_t* a) {
  const HostState& state = stateOf(call);
  engine::setBadge(state.appId, a[0], state.badgeCount);
  return 0;
}

// The app's rows, created on first use. nullptr (the call fails) when the heap is short.
Rows* rowsOf(HostCall& call) {
  HostState& state = stateOf(call);
  if (!state.rows) state.rows.reset(new (std::nothrow) Rows());
  return state.rows.get();
}
int32_t rowsClear(HostCall& call, const int32_t*) {
  Rows* rows = rowsOf(call);
  if (!rows) return -1;
  rows->clear();
  return 0;
}
int32_t rowsAdd(HostCall& call, const int32_t* a) {
  const char* text = call.span(a[3], a[4]);
  Rows* rows = text ? rowsOf(call) : nullptr;
  return rows ? rows->add(a[0], a[1], a[2], text, static_cast<size_t>(a[4])) : -1;
}
int32_t rowsSet(HostCall& call, const int32_t* a) {
  Rows* rows = rowsOf(call);
  return rows && rows->set(a[0], a[1], a[2]) ? 0 : -1;
}
// cppcheck-suppress constParameterCallback ; must match HostFn
int32_t rowsGet(HostCall& call, const int32_t* a) {
  const Rows* rows = stateOf(call).rows.get();
  if (!rows) return -1;
  return a[0] == 0 ? rows->focus() : a[0] == 1 ? rows->size() : -1;
}
// cppcheck-suppress constParameterCallback ; must match HostFn
int32_t rowsShow(HostCall& call, const int32_t*) {
  return stateOf(call).list.add(DrawOp::Rows, 0, 0, nullptr, 0) ? 0 : -1;
}

// v4: one line in the TTL sync log (what a fetch run reports, e.g. its logo diagnostics).
int32_t syncLog(HostCall& call, const int32_t* a) {
  const char* text = call.span(a[0], a[1]);
  if (!text || a[1] > 160) return -1;
  ttlAppendSyncLog(std::string(text, static_cast<size_t>(a[1])));
  return 0;
}

// cppcheck-suppress constParameterCallback ; must match HostFn
int32_t exitApp(HostCall& call, const int32_t*) {
  stateOf(call).exitRequested = true;
  return 0;
}

// Host API v1 rows, then v2 (view_*). Append-only: new rows go at the end, names never change. Last column =
// permission.
constexpr HostImport kImports[] = {
    {"ui_clear", "i()", 0, uiClear, kPermUi},
    {"ui_header", "i(ii)", 2, uiHeader, kPermUi},
    {"ui_text", "i(iiii)", 4, uiText, kPermUi},
    {"ui_bigtext", "i(iii)", 3, uiBigText, kPermUi},
    {"ui_hints", "i(ii)", 2, uiHints, kPermUi},
    {"ui_size", "i(i)", 1, uiSize, kPermUi},
    {"store_get", "i(iii)", 3, storeGet, kPermStore},
    {"store_set", "i(iii)", 3, storeSet, kPermStore},
    {"now_ms", "i()", 0, nowMs, 0},
    {"log", "i(ii)", 2, log, 0},
    {"exit", "i()", 0, exitApp, 0},
    {"in_size", "i(ii)", 2, inSize, kPermInRead},
    {"in_read", "i(iiiii)", 5, inRead, kPermInRead},
    {"out_size", "i(ii)", 2, outSize, kPermOutWrite},
    {"out_read", "i(iiiii)", 5, outRead, kPermOutWrite},
    {"out_write", "i(iiiii)", 5, outWrite, kPermOutWrite},
    {"out_remove", "i(ii)", 2, outRemove, kPermOutWrite},
    // v2
    {"view_open", "i(iiii)", 4, viewOpen, kPermView},
    {"view_nav", "i(ii)", 2, viewNav, kPermView},
    {"view_get", "i(i)", 1, viewGet, kPermView},
    {"view_doc", "i()", 0, viewDoc, kPermView},
    {"view_show", "i()", 0, viewShow, kPermView},
    {"view_refresh", "i()", 0, viewRefresh, kPermView},  // core 3
    // v3 (core 5)
    {"stat_get", "i(ii)", 2, statGet, kPermStats},
    {"time_now", "i(i)", 1, timeNow, kPermClock},
    {"badge_set", "i(i)", 1, badgeSet, kPermUi},
    {"rows_clear", "i()", 0, rowsClear, kPermUi},
    {"rows_add", "i(iiiii)", 5, rowsAdd, kPermUi},
    {"rows_set", "i(iii)", 3, rowsSet, kPermUi},
    {"rows_get", "i(i)", 1, rowsGet, kPermUi},
    {"rows_show", "i()", 0, rowsShow, kPermUi},
    // v4 (core 6)
    {"sync_log", "i(ii)", 2, syncLog, 0},
};

}  // namespace

const HostImport* hostImports(size_t& count) {
  count = std::size(kImports);
  return kImports;
}

bool hasDirtyValues(const HostState& state) {
  return std::any_of(state.values.begin(), state.values.begin() + state.valueCount,
                     [](const HostState::Value& v) { return v.dirty; });
}

void flushValues(HostState& state) {
  for (uint8_t i = 0; i < state.valueCount; ++i) {
    HostState::Value& slot = state.values[i];
    // A failed write stays dirty and is retried on the next flush.
    if (slot.dirty) slot.dirty = !apps::saveValue(state.statePath.c_str(), slot.key, static_cast<uint32_t>(slot.value));
  }
}

}  // namespace tta
