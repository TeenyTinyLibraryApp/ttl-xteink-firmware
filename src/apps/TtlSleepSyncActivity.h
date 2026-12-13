// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <vector>

#include "activities/Activity.h"
#include "apps/AppIcon.h"
#include "tta/TtaRegistry.h"

// "Syncing before sleep…": the screen apps::sleepsync::beforeSleep() puts up while One Sync runs on the
// way into sleep. Laid out like the One Sync busy screen: Teeny's face in its icon box, the heading, the
// app or book being synced, the boxed icons of the apps in One Sync, the progress bar and Cancel. Only
// draws: the sync loop owns the buttons (Back = Cancel) and the state (sleepsync::screenState()).
class TtlSleepSyncActivity final : public Activity {
 public:
  TtlSleepSyncActivity(GfxRenderer& renderer, MappedInputManager& input) : Activity("TtlSleepSync", renderer, input) {}

  bool preventAutoSleep() override { return true; }
  void onEnter() override;
  void render(RenderLock&&) override;

 private:
  std::vector<tta::AppEntry> apps_;
  apps::AppIconSet icons_;
};
