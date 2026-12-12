// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSleepSync.h"

#ifdef SIMULATOR
#include <HalStorage.h>
#include <Memory.h>

#include "activities/ActivityManager.h"
#include "apps/TtlSleepSyncActivity.h"
#endif

#include <cstdio>

namespace apps::sleepsync {

Prefs& prefs() {
  static Prefs p;  // UI mock: defaults only, not saved yet
  return p;
}

void nextEvery(Prefs& p) {
  constexpr size_t n = sizeof(kEveryChoices) / sizeof(kEveryChoices[0]);
  for (size_t i = 0; i < n; ++i) {
    if (kEveryChoices[i] == p.everyHours) {
      p.everyHours = kEveryChoices[(i + 1) % n];
      return;
    }
  }
  p.everyHours = kEveryChoices[0];
}

const char* summary(const Prefs& p, char* buf, const size_t size) {
  if (p.beforeSleep && p.whileAsleep) return "Both";
  if (p.beforeSleep) return "Before sleep";
  if (p.whileAsleep) {
    std::snprintf(buf, size, "Every %u h", static_cast<unsigned>(p.everyHours));
    return buf;
  }
  return "Off";
}

#ifdef SIMULATOR
void previewIfRequested(GfxRenderer& renderer, MappedInputManager& input) {
  static bool done = false;
  if (done || !Storage.exists("/TTL/System/sleep-preview")) return;
  done = true;
  auto screen = makeUniqueNoThrow<TtlSleepSyncActivity>(renderer, input);
  if (screen) activityManager.pushActivity(std::move(screen));
}
#endif

}  // namespace apps::sleepsync
