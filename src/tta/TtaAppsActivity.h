// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <vector>

#include "activities/Activity.h"
#include "tta/TtaRegistry.h"
#include "util/ButtonNavigator.h"

// Apps: the installed Teeny Tiny Apps from the registry scan (no hard-coded rows). Confirm opens
// the selected app, Right removes it (after a confirmation; Out is parked in .pending). The list is
// freed while an app runs and rescanned when it returns, so the VM gets that RAM.
class TtaAppsActivity final : public Activity {
 public:
  TtaAppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TtaApps", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void rescan();
  void open();
  void confirmRemove();

  std::vector<tta::AppEntry> apps_;
  ButtonNavigator buttonNavigator_;
  int selected_ = 0;
};
