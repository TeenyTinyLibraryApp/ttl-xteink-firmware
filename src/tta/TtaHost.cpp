// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaHost.h"

#include <Arduino.h>
#include <Logging.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string_view>

#include "apps/AppValues.h"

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

// cppcheck-suppress constParameterCallback ; must match HostFn
int32_t exitApp(HostCall& call, const int32_t*) {
  stateOf(call).exitRequested = true;
  return 0;
}

// Host API v1 for T1. Append-only: new rows go at the end, names never change.
constexpr HostImport kImports[] = {
    {"ui_clear", "i()", 0, uiClear},      {"ui_header", "i(ii)", 2, uiHeader},
    {"ui_text", "i(iiii)", 4, uiText},    {"ui_bigtext", "i(iii)", 3, uiBigText},
    {"ui_hints", "i(ii)", 2, uiHints},    {"ui_size", "i(i)", 1, uiSize},
    {"store_get", "i(iii)", 3, storeGet}, {"store_set", "i(iii)", 3, storeSet},
    {"now_ms", "i()", 0, nowMs},          {"log", "i(ii)", 2, log},
    {"exit", "i()", 0, exitApp},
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
