// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSleepSync.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "WifiCredentialStore.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "apps/AppValues.h"
#include "apps/TtlSleepSyncActivity.h"
#include "components/TouchActionBar.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSyncSession.h"
#include "ttl/TtlSyncStore.h"

#ifndef SIMULATOR
#include <esp_sleep.h>
#else
#include <HalDisplay.h>
#endif

namespace apps::sleepsync {

namespace {

// Own file and keys: never CrossPoint's KOReader "koSyncOnSleep".
constexpr char kPrefsPath[] = "/TTL/System/Engine/sleep-sync.json";
constexpr char kKeyBefore[] = "ttlSleepBefore";
constexpr char kKeyWhile[] = "ttlSleepWhile";
constexpr char kKeyEvery[] = "ttlSleepEveryH";
constexpr char kKeyLast[] = "ttlSleepLastAt";
constexpr uint32_t kRepaintMs = 3000;
constexpr time_t kClockValid = 1700000000;  // before this the clock was never set

ScreenState screen;

struct Run {
  Cause cause = Cause::Timer;
  uint32_t startMs = 0;
  uint32_t paintMs = 0;
  bool cancel = false;
  bool userCancel = false;
  GfxRenderer* renderer = nullptr;  // before sleep only: the screen is up
  MappedInputManager* input = nullptr;
};

bool readBattery(uint16_t& percent) { return powerManager.readBatteryPercentage(percent); }

void log(const Run& run, const char* result, const std::string& detail) {
  const unsigned secs = static_cast<unsigned>((millis() - run.startMs) / 1000);
  char line[96];
  std::snprintf(line, sizeof(line), "sleep-sync %s: %s in %us", causeName(run.cause), result, secs);
  ttlAppendSyncLog(detail.empty() ? std::string(line) : std::string(line) + " (" + detail + ")");
  LOG_INF("SLP", "%s", line);
}

void onStatus(const TtlSyncStatus& status, void* ctx) {
  const auto* run = static_cast<Run*>(ctx);
  if (!run->renderer) return;
  const std::string& text = status.card.heading.empty() ? status.title : status.card.heading;
  RenderLock lock;
  std::snprintf(screen.line, sizeof(screen.line), "%s", text.c_str());
  if (status.total > 0) screen.percent = status.index * 100 / status.total;
}

void onProgress(const size_t bytes, const size_t total, void* ctx) {
  if (!static_cast<Run*>(ctx)->renderer || total == 0) return;
  screen.percent = static_cast<int>(bytes * 100 / total);
}

void pump(void* ctx) {
  auto* run = static_cast<Run*>(ctx);
  const uint32_t now = millis();
  if (overCap(run->cause, run->startMs, now)) run->cancel = true;
  if (run->input) {
    run->input->update(true);
    // Back, or the Cancel tap button TtlSleepSyncActivity draws on touch boards.
    if (run->input->wasPressed(MappedInputManager::Button::Back) ||
        run->input->isPressed(MappedInputManager::Button::Back) ||
        (run->renderer && touch_action_bar::tapped(*run->renderer, *run->input, tr(STR_CANCEL), nullptr) ==
                              touch_action_bar::Tap::Back)) {
      run->cancel = run->userCancel = true;
    }
  }
  if (run->renderer && now - run->paintMs >= kRepaintMs) {
    run->paintMs = now;
    activityManager.requestUpdate(true);
  }
}

void releaseMemory(void* ctx) {
  const auto* run = static_cast<Run*>(ctx);
  if (!run->renderer) return;
  RenderLock lock;
  if (auto* fcm = run->renderer->getFontCacheManager()) fcm->releaseSdFontCaches();
}

// Shared by both causes: checks, Wi-Fi, One Sync under the cap, one log line, Last sleep sync.
void runSync(Run& run, const JoinWifi join, const bool frameKept, void (*showScreen)(Run&)) {
  run.startMs = millis();
  Prefs prefs = loadPrefs();
  uint16_t battery = 0;
  const bool known = readBattery(battery);
  WIFI_STORE.loadFromFile();
  const bool wifiSaved = WIFI_STORE.getCredentialCount() > 0;
  const Skip skip = skipReason(prefs, run.cause, TTL_STORE.hasToken(), wifiSaved, known, battery, frameKept);
  if (skip == Skip::Off) return;
  if (skip != Skip::None) {
    log(run, "skipped", skipName(skip));
    return;
  }
  if (showScreen) showScreen(run);
  if (!join(false)) {
    log(run, "skipped", "no network joined");
    return;
  }
  TtlSyncCallbacks callbacks;
  callbacks.ctx = &run;
  callbacks.cancel = &run.cancel;
  callbacks.onStatus = onStatus;
  callbacks.onProgress = onProgress;
  callbacks.pump = pump;
  callbacks.releaseMemory = releaseMemory;
  const TtlSyncRunResult result = ttlRunSync(callbacks);
  const char* outcome = result.ok ? "ok" : run.userCancel ? "cancelled" : result.cancelled ? "time cap" : "failed";
  log(run, outcome, result.message);
  const time_t now = time(nullptr);
  if (result.ok && now > kClockValid) {
    prefs.lastAt = static_cast<uint32_t>(now);
    saveValue(kPrefsPath, kKeyLast, prefs.lastAt);
  }
}

void showBeforeSleepScreen(Run& run) {
  screen = ScreenState{};
  auto view = makeUniqueNoThrow<TtlSleepSyncActivity>(*run.renderer, *run.input);
  if (!view) return;
  activityManager.replaceActivity(std::move(view));  // frees the reader's heap for TLS, as goToSleep() would
  activityManager.loop();
  activityManager.requestUpdateAndWait();
  run.paintMs = millis();
}

bool sleepKeepsFrame() {
  const uint8_t mode = SETTINGS.sleepScreen;
  return mode == CrossPointSettings::SLEEP_SCREEN_MODE::QUICK_RESUME ||
         mode == CrossPointSettings::SLEEP_SCREEN_MODE::TRANSPARENT_CUSTOM ||
         mode == CrossPointSettings::SLEEP_SCREEN_MODE::COVER_TRANSPARENT;
}

#ifdef SIMULATOR
// Screenshot entry (simulator builds only): /TTL/System/sleep-preview shows the screen for 3 s on sleep.
bool simPreview(Run& run) {
  if (!Storage.exists("/TTL/System/sleep-preview")) return false;
  showBeforeSleepScreen(run);
  std::snprintf(screen.line, sizeof(screen.line), "News");
  screen.percent = 40;
  activityManager.requestUpdateAndWait();
  for (int i = 0; i < 30; ++i) {  // input polling runs the simulator's scripted screenshots
    run.input->update(true);
    display.presentIfNeeded();  // the simulator's main loop is blocked here: present and take screenshots
    delay(100);
  }
  return true;
}
#endif

}  // namespace

const ScreenState& screenState() { return screen; }

Prefs loadPrefs() {
  Prefs prefs;
  prefs.beforeSleep = loadValue(kPrefsPath, kKeyBefore, 0) != 0;
  prefs.whileAsleep = loadValue(kPrefsPath, kKeyWhile, 0) != 0;
  prefs.everyHours = validEvery(loadValue(kPrefsPath, kKeyEvery, kDefaultEvery));
  prefs.lastAt = loadValue(kPrefsPath, kKeyLast, 0);
  return prefs;
}

void savePrefs(const Prefs& prefs) {
  saveValue(kPrefsPath, kKeyBefore, prefs.beforeSleep ? 1 : 0);
  saveValue(kPrefsPath, kKeyWhile, prefs.whileAsleep ? 1 : 0);
  saveValue(kPrefsPath, kKeyEvery, validEvery(prefs.everyHours));
}

void formatLast(const uint32_t lastAt, char* buf, const size_t size) {
  if (lastAt == 0) {
    std::snprintf(buf, size, "Never");
    return;
  }
  const time_t at = static_cast<time_t>(lastAt);
  const time_t now = time(nullptr);
  struct tm when{};
  struct tm today{};
  localtime_r(&at, &when);
  localtime_r(&now, &today);
  const bool sameDay = when.tm_year == today.tm_year && when.tm_yday == today.tm_yday;
  if (std::strftime(buf, size, sameDay ? "%I:%M %p" : "%d %b", &when) == 0) {
    std::snprintf(buf, size, "-");
    return;
  }
  if (buf[0] == '0') std::memmove(buf, buf + 1, std::strlen(buf));  // "07:12 PM" -> "7:12 PM"
}

void beforeSleep(GfxRenderer& renderer, MappedInputManager& input, const JoinWifi join, const bool allowNetwork) {
  if (!allowNetwork) return;
  Run run;
  run.cause = Cause::BeforeSleep;
  run.renderer = &renderer;
  run.input = &input;
#ifdef SIMULATOR
  if (simPreview(run)) return;
#endif
  runSync(run, join, sleepKeepsFrame(), showBeforeSleepScreen);
}

void armWake() {
  uint16_t battery = 0;
  const bool known = readBattery(battery);
  const uint64_t us = wakeAfterUs(loadPrefs(), known, battery);
#ifndef SIMULATOR
  if (us > 0) {
    esp_sleep_enable_timer_wakeup(us);
  } else {
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);  // ESP_ERR_INVALID_STATE when unarmed: fine
  }
  powerManager.keepBatteryOnInSleep(us > 0);  // X4: battery off in sleep unless the timer must fire
#endif
  if (us > 0) LOG_DBG("SLP", "Sleep sync timer: %lu min", static_cast<unsigned long>(us / 60000000ULL));
}

bool onBoot(const JoinWifi join) {
#ifndef SIMULATOR
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
    // Timer wake: no paint (the sleep image stays), no Bluetooth, back to sleep after the sync.
    Run run;
    run.cause = Cause::Timer;
    runSync(run, join, false, nullptr);
    if (WiFi.getMode() != WIFI_MODE_NULL) {
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
    }
    armWake();
    return true;
  }
#else
  (void)join;
#endif
  armWake();  // a wake this boot rejects (ghost press, USB) sleeps with the same timer
  return false;
}

}  // namespace apps::sleepsync
