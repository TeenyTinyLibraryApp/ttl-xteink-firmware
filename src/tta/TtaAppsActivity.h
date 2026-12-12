// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <string>
#include <vector>

#include "activities/Activity.h"
#include "apps/AppPrefs.h"
#include "tta/TtaInstaller.h"
#include "tta/TtaRegistry.h"
#include "ttl/TtlSyncCore.h"
#include "util/ButtonNavigator.h"

// Apps: the installed Teeny Tiny Apps from the registry scan, then "Install N waiting" when .tta packages
// wait in the SD inbox. Each app row is [name | gear]: Right moves to the gear, Left back; Confirm opens the
// app, or on the gear that app's Settings screen (Pin to Home, In One Sync, Sync this app now, Remove app:
// settings live only there). The list is freed while an app runs or installs.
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
  void openSettings();
  void installInbox();
  int rowCount() const;
  // App index of a list row, or -1 (the Install row).
  int appAt(int row) const;
  std::string rowLabel(int row) const;

  std::vector<tta::AppEntry> apps_;
  std::vector<std::array<uint8_t, tta::kIconBytes>> icons_;  // per app (valid when iconSlots_[i])
  std::vector<const uint8_t*> iconSlots_;
  apps::AppPrefs prefs_;
  std::vector<ttl::TtlUpdate> updates_;  // pending update alerts (star on the row)
  ButtonNavigator buttonNavigator_;
  std::string status_;  // result of the last install
  int selected_ = 0;
  bool gear_ = false;  // the focus is on the row's gear
  uint8_t inbox_ = 0;  // .tta files waiting in the inbox
};
