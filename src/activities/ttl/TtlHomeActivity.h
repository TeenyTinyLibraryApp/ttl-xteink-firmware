// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "activities/Activity.h"
#include "apps/HomeLayout.h"
#include "apps/TtlSleepSync.h"

// TTL Home screen (opened from the Teeny Tiny Library button on Home). Since 0.20.3 it is the only TTL page.
// Top level: device/pairing status card plus four group rows (Sync, Firmware, Apps, Account). Each group opens a
// sub-page in this same activity (no extra heap). Back from a sub-page returns here with that group still focused.
// The status card opens Account. Jobs run in activities pushed on top, so Back returns to the sub-page.
class TtlHomeActivity final : public Activity {
 public:
  TtlHomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TtlHome", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  int focus_ = 1;     // top-level slot: 0 = status card, 1..4 = groups
  int group_ = -1;    // -1 = top level, else the open group
  int subFocus_ = 0;  // selected row on the open group sub-page
  apps::sleepsync::Prefs sleepPrefs_;
  std::string accountValue_;
  std::string serverValue_;

  void refreshValues();
  void activateTop(int slot);
  void activateSub(int row);
  void openGroup(int group);
  void leaveGroup();
  void startSync(uint8_t job);
  void openPairing();
  void confirmSignOut();
  void editServer();
  void drawStatusCard(int x, int y, int w, int h) const;
  void drawRow(int x, int y, int w, int h, const uint8_t* icon, const char* title, const char* subtitle,
               const char* value, bool focused) const;
  const char* groupSubtitle(int group, char* buf, size_t size);
  const char* subValue(int row, char* buf, size_t size);
  apps::HomeRect topSlotRect(int slot) const;
  apps::HomeRect subRowRect(int row) const;
  int subRowCount() const;
};

// Last successful One Sync time (epoch seconds), stored in /TTL/System/Out/last-sync.txt.
void ttlNoteSyncDone();
