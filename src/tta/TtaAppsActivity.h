// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <vector>

#include "activities/Activity.h"
#include "tta/TtaInstaller.h"
#include "tta/TtaRegistry.h"
#include "ttl/TtlSyncCore.h"
#include "util/ButtonNavigator.h"

// Apps: the installed Teeny Tiny Apps from the registry scan (no hard-coded rows). Confirm opens
// the selected app, Right removes it (after a confirmation; Out is parked in .pending), Left installs
// the .tta packages waiting in the SD inbox (only when there are some; nothing installs by itself).
// The list is freed while an app runs or installs and rescanned afterwards, so the VM gets that RAM.
class TtaAppsActivity final : public Activity {
 public:
  TtaAppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TtaApps", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void rescan();
  void open();  // shows a pending update alert first
  void launch();
  void confirmRemove();
  void installInbox();

  std::vector<tta::AppEntry> apps_;
  std::vector<ttl::TtlUpdate> updates_;  // pending update alerts (star on the row)
  ButtonNavigator buttonNavigator_;
  std::string status_;  // result of the last install
  int selected_ = 0;
  uint8_t inbox_ = 0;  // .tta files waiting in the inbox
};
