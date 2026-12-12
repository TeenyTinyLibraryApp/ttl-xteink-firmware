// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

// Pure Sync on sleep rules (host-tested in test/ttl_sleep_sync).
#include <algorithm>
#include <cstdio>

#include "apps/TtlSleepSync.h"

namespace apps::sleepsync {

namespace {
constexpr size_t kChoices = sizeof(kEveryChoices) / sizeof(kEveryChoices[0]);
}

uint8_t validEvery(const uint32_t hours) {
  const uint8_t* end = kEveryChoices + kChoices;
  return std::find(kEveryChoices, end, hours) != end ? static_cast<uint8_t>(hours) : kDefaultEvery;
}

uint8_t nextEvery(const uint8_t hours) {
  for (size_t i = 0; i < kChoices; ++i) {
    if (kEveryChoices[i] == hours) return kEveryChoices[(i + 1) % kChoices];
  }
  return kDefaultEvery;
}

Skip skipReason(const Prefs& prefs, const Cause cause, const bool paired, const bool wifiSaved, const bool batteryKnown,
                const uint16_t battery, const bool frameKept) {
  const bool before = cause == Cause::BeforeSleep;
  if (before ? !prefs.beforeSleep : !prefs.whileAsleep) return Skip::Off;
  if (before && frameKept) return Skip::FrameKept;
  if (!paired) return Skip::NotPaired;
  if (!wifiSaved) return Skip::NoWifi;
  if (batteryKnown && battery < (before ? kMinBatteryBefore : kMinBatteryTimer)) return Skip::LowBattery;
  return Skip::None;
}

bool overCap(const Cause cause, const uint32_t startMs, const uint32_t nowMs) {
  return nowMs - startMs >= (cause == Cause::BeforeSleep ? kCapBeforeMs : kCapTimerMs);
}

uint64_t wakeAfterUs(const Prefs& prefs, const bool batteryKnown, const uint16_t battery) {
  if (!prefs.whileAsleep || (batteryKnown && battery < kMinBatteryTimer)) return 0;
  return static_cast<uint64_t>(validEvery(prefs.everyHours)) * 3600ULL * 1000000ULL;
}

const char* summary(const Prefs& prefs, char* buf, const size_t size) {
  if (prefs.beforeSleep && prefs.whileAsleep) return "Both";
  if (prefs.beforeSleep) return "Before sleep";
  if (!prefs.whileAsleep) return "Off";
  std::snprintf(buf, size, "Every %u h", static_cast<unsigned>(validEvery(prefs.everyHours)));
  return buf;
}

const char* causeName(const Cause cause) { return cause == Cause::BeforeSleep ? "before sleep" : "timer"; }

const char* skipName(const Skip skip) {
  switch (skip) {
    case Skip::None:
      return "run";
    case Skip::Off:
      return "off";
    case Skip::NotPaired:
      return "not paired";
    case Skip::NoWifi:
      return "no saved Wi-Fi";
    case Skip::LowBattery:
      return "low battery";
    case Skip::FrameKept:
      return "sleep screen keeps the frame";
  }
  return "?";
}

}  // namespace apps::sleepsync
