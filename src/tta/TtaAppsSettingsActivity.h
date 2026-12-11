// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <vector>

#include "activities/UiListActivity.h"
#include "apps/AppPrefs.h"
#include "tta/TtaRegistry.h"

// Settings > Apps Settings: the installed apps; Confirm opens one app's rows: Pin to Home, In One Sync
// (net.fetch apps; stored for One Sync), Remove app. A device Remove is marked in apps.tsv so the next
// sync tells the portal and does not install the app again.
class TtaAppsSettingsActivity final : public UiListActivity {
 public:
  TtaAppsSettingsActivity(GfxRenderer& renderer, MappedInputManager& input)
      : UiListActivity("TtaAppsSettings", renderer, input) {}
  void onEnter() override;

 private:
  enum Row : uint8_t { kPin, kSync, kRemove };

  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  void reload();
  void openApp(int index);
  Row appRow(int index) const;  // per-app screen row -> action (In One Sync only for fetch apps)
  void confirmRemove();

  std::vector<tta::AppEntry> apps_;
  apps::AppPrefs prefs_;
  std::vector<freeink::ui::ListItem> rows_;
  int app_ = -1;  // -1 = the list of apps
  int listSelected_ = 0;
};
