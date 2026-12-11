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

// Apps: "One Sync" first, then the installed Teeny Tiny Apps from the registry scan, then "Install N
// waiting" when .tta packages wait in the SD inbox. Apps with net.fetch are split rows [App | Sync]
// (Left/Right pick the half). Confirm opens (or syncs); a long Confirm pins/unpins the app on Home.
// Removing lives in Settings > Apps Settings. The list is freed while an app runs or installs.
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
  void togglePin();
  void installInbox();
  int rowCount() const;
  // App index of a list row, or -1 (One Sync / Install rows).
  int appAt(int row) const;
  std::string rowLabel(int row) const;

  std::vector<tta::AppEntry> apps_;
  std::vector<std::array<uint8_t, tta::kIconBytes>> icons_;  // per app (valid when iconSlots_[i])
  std::vector<const uint8_t*> iconSlots_;
  apps::AppPrefs prefs_;
  std::vector<ttl::TtlUpdate> updates_;  // pending update alerts (star on the row)
  ButtonNavigator buttonNavigator_;
  std::string status_;  // result of the last install / pin
  int selected_ = 0;
  bool syncHalf_ = false;  // right half of a split row
  uint8_t inbox_ = 0;      // .tta files waiting in the inbox
};
