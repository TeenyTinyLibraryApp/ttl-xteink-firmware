// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include "activities/Activity.h"

// TTL 0.20.0 TTL Home screen (opened from the Teeny Tiny Library button on Home): a Device & Pairing status
// card, then One Sync, Check Firmware Update, Check App Updates and Rollback Firmware. Circular Up/Down on
// button boards, taps on touch boards. Sync jobs run in TtlSyncActivity pushed on top, so Back returns here.
class TtlHomeActivity final : public Activity {
 public:
  TtlHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TtlHome", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  static constexpr int kActions = 4;
  // Focus 0 is the device / pairing card; 1..kActions are the action rows.
  static constexpr int kSlots = kActions + 1;
  int focus_ = 1;
  void activate(int index);
  void openPairing();
  void drawStatusCard(int x, int y, int w, int h) const;
};

// Last successful One Sync time (epoch seconds), stored in /TTL/System/Out/last-sync.txt.
void ttlNoteSyncDone();
