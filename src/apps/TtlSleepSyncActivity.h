// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <vector>

#include "activities/Activity.h"
#include "apps/AppIcon.h"
#include "apps/AppRegistry.h"
#include "tta/TtaRegistry.h"

// The short screen shown while One Sync runs before the X4 sleeps ("Sync before sleep"). UI mock
// (sleep-ui branch): laid out like the One Sync busy screen (centred icon + heading, status line,
// progress bar, Cancel), with the Teeny face in its dock box, "Syncing before sleep…" and the boxed
// icons of the apps in One Sync. The real build will drive the status, progress and app marks from
// the sync session and sleep afterwards.
class TtlSleepSyncActivity final : public Activity {
 public:
  TtlSleepSyncActivity(GfxRenderer& renderer, MappedInputManager& input) : Activity("TtlSleepSync", renderer, input) {}

  bool preventAutoSleep() override { return true; }
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  std::vector<tta::AppEntry> apps_;
  std::vector<std::array<uint8_t, apps::kIconBytes>> bits_;
  std::vector<const uint8_t*> art_;
  int percent_ = 40;  // UI mock
};
