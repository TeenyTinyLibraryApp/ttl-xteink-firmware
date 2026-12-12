// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include <gtest/gtest.h>

#include <string>

#include "apps/TtlSleepSync.h"

using namespace apps::sleepsync;

namespace {
Prefs on() {
  Prefs prefs;
  prefs.beforeSleep = true;
  prefs.whileAsleep = true;
  return prefs;
}
}  // namespace

TEST(TtlSleepSync, DefaultsAreOff) {
  const Prefs prefs;
  EXPECT_FALSE(prefs.beforeSleep);
  EXPECT_FALSE(prefs.whileAsleep);
  EXPECT_EQ(prefs.everyHours, 4);
  EXPECT_EQ(prefs.lastAt, 0u);
  char buf[16];
  EXPECT_STREQ(summary(prefs, buf, sizeof(buf)), "Off");
}

TEST(TtlSleepSync, EveryCyclesAndSnaps) {
  EXPECT_EQ(nextEvery(2), 4);
  EXPECT_EQ(nextEvery(4), 8);
  EXPECT_EQ(nextEvery(8), 12);
  EXPECT_EQ(nextEvery(12), 2);
  EXPECT_EQ(nextEvery(5), kDefaultEvery);
  EXPECT_EQ(validEvery(12), 12);
  EXPECT_EQ(validEvery(0), kDefaultEvery);
  EXPECT_EQ(validEvery(1000), kDefaultEvery);
}

TEST(TtlSleepSync, Summary) {
  char buf[16];
  Prefs prefs;
  prefs.beforeSleep = true;
  EXPECT_STREQ(summary(prefs, buf, sizeof(buf)), "Before sleep");
  prefs = Prefs{};
  prefs.whileAsleep = true;
  prefs.everyHours = 12;
  EXPECT_STREQ(summary(prefs, buf, sizeof(buf)), "Every 12 h");
  EXPECT_STREQ(summary(on(), buf, sizeof(buf)), "Both");
}

TEST(TtlSleepSync, SkipRules) {
  const Prefs prefs = on();
  EXPECT_EQ(skipReason(Prefs{}, Cause::BeforeSleep, true, true, true, 90, false), Skip::Off);
  EXPECT_EQ(skipReason(Prefs{}, Cause::Timer, true, true, true, 90, false), Skip::Off);
  EXPECT_EQ(skipReason(prefs, Cause::BeforeSleep, true, true, true, 90, false), Skip::None);
  EXPECT_EQ(skipReason(prefs, Cause::BeforeSleep, true, true, true, 90, true), Skip::FrameKept);
  EXPECT_EQ(skipReason(prefs, Cause::Timer, true, true, true, 90, true), Skip::None);  // timer never paints
  EXPECT_EQ(skipReason(prefs, Cause::Timer, false, true, true, 90, false), Skip::NotPaired);
  EXPECT_EQ(skipReason(prefs, Cause::Timer, true, false, true, 90, false), Skip::NoWifi);
}

TEST(TtlSleepSync, BatteryFloors) {
  const Prefs prefs = on();
  EXPECT_EQ(skipReason(prefs, Cause::BeforeSleep, true, true, true, 14, false), Skip::LowBattery);
  EXPECT_EQ(skipReason(prefs, Cause::BeforeSleep, true, true, true, 15, false), Skip::None);
  EXPECT_EQ(skipReason(prefs, Cause::Timer, true, true, true, 19, false), Skip::LowBattery);
  EXPECT_EQ(skipReason(prefs, Cause::Timer, true, true, true, 20, false), Skip::None);
  // An unreadable gauge is not a low battery.
  EXPECT_EQ(skipReason(prefs, Cause::Timer, true, true, false, 0, false), Skip::None);
}

TEST(TtlSleepSync, TimeCaps) {
  EXPECT_FALSE(overCap(Cause::BeforeSleep, 1000, 1000 + kCapBeforeMs - 1));
  EXPECT_TRUE(overCap(Cause::BeforeSleep, 1000, 1000 + kCapBeforeMs));
  EXPECT_FALSE(overCap(Cause::Timer, 1000, 1000 + kCapBeforeMs));
  EXPECT_TRUE(overCap(Cause::Timer, 1000, 1000 + kCapTimerMs));
  // millis() wraps after ~49 days.
  EXPECT_FALSE(overCap(Cause::Timer, 0xFFFFFF00u, 0x00000100u));
  EXPECT_TRUE(overCap(Cause::Timer, 0xFFFFFF00u, kCapTimerMs));
}

TEST(TtlSleepSync, WakeTimer) {
  Prefs prefs = on();
  EXPECT_EQ(wakeAfterUs(prefs, true, 80), 4ULL * 3600ULL * 1000000ULL);
  prefs.everyHours = 2;
  EXPECT_EQ(wakeAfterUs(prefs, false, 0), 2ULL * 3600ULL * 1000000ULL);
  prefs.everyHours = 0;  // a bad stored value never arms a short timer
  EXPECT_EQ(wakeAfterUs(prefs, true, 80), 4ULL * 3600ULL * 1000000ULL);
  EXPECT_EQ(wakeAfterUs(prefs, true, 19), 0u);
  prefs.whileAsleep = false;
  EXPECT_EQ(wakeAfterUs(prefs, true, 80), 0u);
}

TEST(TtlSleepSync, Names) {
  EXPECT_STREQ(causeName(Cause::BeforeSleep), "before sleep");
  EXPECT_STREQ(causeName(Cause::Timer), "timer");
  EXPECT_STREQ(skipName(Skip::LowBattery), "low battery");
  EXPECT_STREQ(skipName(Skip::NoWifi), "no saved Wi-Fi");
}
