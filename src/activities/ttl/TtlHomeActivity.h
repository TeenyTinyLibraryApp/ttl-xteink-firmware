// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "activities/Activity.h"
#include "apps/HomeLayout.h"
#include "apps/TtlSleepSync.h"

// TTL Home screen (opened from the Teeny Tiny Library button on Home). Since 0.20.3 it is the only TTL page:
// the Device & Pairing status card, One Sync, Check Firmware Update, Check App Updates, Rollback Firmware, and
// the former Settings > Teeny Tiny Library rows (Apps, Home screen, Sync on sleep, Upload system files, Account,
// Server). Compact rows over vertical pages, with page dots in the left margin. Circular Up/Down on button
// boards, taps on touch boards. Jobs run in activities pushed on top, so Back returns here.
class TtlHomeActivity final : public Activity {
 public:
  TtlHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TtlHome", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  int focus_ = 1;
  apps::sleepsync::Prefs sleepPrefs_;
  std::string accountValue_;
  std::string serverValue_;

  void refreshValues();
  void activate(int slot);
  void startSync(uint8_t job);
  void openPairing();
  void confirmSignOut();
  void editServer();
  void drawStatusCard(int x, int y, int w, int h) const;
  const char* rowValue(int row, char* buf, size_t size);
  apps::HomeRect slotRect(int slot, int page) const;
};

// Last successful One Sync time (epoch seconds), stored in /TTL/System/Out/last-sync.txt.
void ttlNoteSyncDone();
