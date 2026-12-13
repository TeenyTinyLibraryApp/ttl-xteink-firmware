// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>

#include "tta/engine/EngineCore.h"

// Teeny Tiny Apps engine (ABI 3): daily counters kept by the firmware, so apps never run in the
// background. Sources: the reader's page-turn hook, CrossPoint's reading-session log (minutes,
// books opened and finished), app documents marked read, and TTL Sync. Files live in
// /TTL/System/Engine/. Local time is the system clock under CrossPoint's timezone setting.
// Main loop only.
namespace tta::engine {

// ReaderActivity::notePageTurn hook: counts forward page turns that follow >= 2 s of reading.
void onPageTurn(bool forward, bool succeeded);
void add(Stat stat, uint32_t n = 1);
// Reads new reading sessions and writes pending counters (app open/exit, sync).
void settle();
// End of a TTL Sync: counts it, settles, refreshes Out/stats.tsv of every app with "stats".
void onSync();

// ABI 3 helpers. stat(): dayOffset 0 = today .. kDays - 1; -1 for bad arguments.
int32_t stat(int32_t kind, int32_t dayOffset);
int32_t timeNow(int32_t which);
int32_t utcOffsetMinutes();

// Home's reading numbers (settles first); false when the clock is unknown.
bool homeNumbers(HomeNumbers& out);

// Local day number now (0 when the clock is unknown); badges and counters use it.
int32_t today();
// The app's tile badge (apps.tsv). persistent: manifest "badge": "count" (shown until changed), else
// shown only today. Writes only when the value changes.
void setBadge(const std::string& appId, int32_t value, bool persistent);

}  // namespace tta::engine
