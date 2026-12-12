// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>

class GfxRenderer;
class MappedInputManager;

// Sync on sleep settings (Settings > Teeny Tiny Library > Sync on sleep). UI mock (sleep-ui branch):
// the values live in RAM only; the real build will save them with the other TTL device settings.
//   Before sleep: the power button runs One Sync, then the X4 sleeps.
//   While asleep: the X4 wakes every N hours, syncs on Wi-Fi and sleeps again.
namespace apps::sleepsync {

inline constexpr uint8_t kEveryChoices[] = {2, 4, 8, 12};  // hours

struct Prefs {
  bool beforeSleep = true;
  bool whileAsleep = false;
  uint8_t everyHours = 4;
  char lastSync[9] = "7:12 PM";  // "" = never
};

Prefs& prefs();
// Next "Every" choice (2 > 4 > 8 > 12 > 2).
void nextEvery(Prefs& p);
// Value hint for the Settings > Teeny Tiny Library row: "Off", "Before sleep", "Every 4 h" or "Both".
const char* summary(const Prefs& p, char* buf, size_t size);

#ifdef SIMULATOR
// UI mock screenshot hook: when /TTL/System/sleep-preview exists on the SD, Home opens the
// "Syncing before sleep…" screen once. Simulator only; never built into the device firmware.
void previewIfRequested(GfxRenderer& renderer, MappedInputManager& input);
#endif

}  // namespace apps::sleepsync
