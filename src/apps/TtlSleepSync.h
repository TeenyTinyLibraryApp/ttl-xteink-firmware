// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>

class GfxRenderer;
class MappedInputManager;

// Sync on sleep (TTL layer; Settings > Teeny Tiny Library > Sync on sleep). Not CrossPoint's KOReader
// "Sync On Sleep": these values use their own file and "ttlSleep*" keys.
//   Before sleep: a power-button sleep shows "Syncing before sleep…", runs One Sync (90 s cap), then sleeps.
//   While asleep: the X4 keeps its battery on in deep sleep and wakes on a timer every N hours, runs One
//   Sync headless (120 s cap) without touching the screen, and sleeps again.
// Core hooks (main.cpp): beforeSleep() and armWake() in enterDeepSleep(), onBoot() in setup().
// The rules below are pure (host-tested); the rest is in TtlSleepSync.cpp.
namespace apps::sleepsync {

inline constexpr uint8_t kEveryChoices[] = {2, 4, 8, 12};  // hours
inline constexpr uint8_t kDefaultEvery = 4;
inline constexpr uint16_t kMinBatteryBefore = 15;  // %
inline constexpr uint16_t kMinBatteryTimer = 20;   // %
inline constexpr uint32_t kCapBeforeMs = 90000;
inline constexpr uint32_t kCapTimerMs = 120000;

enum class Cause : uint8_t { BeforeSleep, Timer };
enum class Skip : uint8_t { None, Off, NotPaired, NoWifi, LowBattery, FrameKept };

struct Prefs {
  bool beforeSleep = false;
  bool whileAsleep = false;
  uint8_t everyHours = kDefaultEvery;
  uint32_t lastAt = 0;  // epoch seconds of the last sleep sync that finished ok; 0 = never
};

// A stored hour count, or the default when it is not one of kEveryChoices.
uint8_t validEvery(uint32_t hours);
// The next "Every" choice (2 > 4 > 8 > 12 > 2).
uint8_t nextEvery(uint8_t hours);
// Why a sleep sync must not run (None = run). wifiSaved: at least one saved network. batteryKnown false = an unreadable
// gauge, which never skips. frameKept: the sleep screen reuses the current frame (Quick Resume, Transparent), so a
// before-sleep screen would end up in the sleep image.
Skip skipReason(const Prefs& prefs, Cause cause, bool paired, bool wifiSaved, bool batteryKnown, uint16_t battery,
                bool frameKept);
// The cause's hard time cap has passed (millis() wrap-safe).
bool overCap(Cause cause, uint32_t startMs, uint32_t nowMs);
// Timer wake-up in microseconds, or 0 = no timer (While asleep off, or a known battery below kMinBatteryTimer).
uint64_t wakeAfterUs(const Prefs& prefs, bool batteryKnown, uint16_t battery);
// Value hint for the Settings row: "Off", "Before sleep", "Every 4 h" or "Both".
const char* summary(const Prefs& prefs, char* buf, size_t size);
const char* causeName(Cause cause);
const char* skipName(Skip skip);

// --- device (TtlSleepSync.cpp) ----------------------------------------------------------------------
using JoinWifi = bool (*)(bool showPopup);  // main.cpp's joinWifiForSleep (saved networks, 20% floor)

Prefs loadPrefs();
void savePrefs(const Prefs& prefs);
// "Never", "7:12 PM" (today) or "12 Dec".
void formatLast(uint32_t lastAt, char* buf, size_t size);

// enterDeepSleep(), power-button sleep, after the plugin events: the before-sleep sync when it is on.
void beforeSleep(GfxRenderer& renderer, MappedInputManager& input, JoinWifi join, bool allowNetwork);
// enterDeepSleep(), right before powerManager.startDeepSleep(): arms or clears the timer wake.
void armWake();
// setup(), before any paint: arms the timer for this boot's sleeps; on a timer wake runs the headless sync
// and returns true, and the caller goes straight back to deep sleep.
bool onBoot(JoinWifi join);

// What the "Syncing before sleep…" screen shows (TtlSleepSyncActivity reads it under the render lock).
struct ScreenState {
  char line[48] = "";  // the app or book being synced
  int percent = 0;
};
const ScreenState& screenState();

}  // namespace apps::sleepsync
