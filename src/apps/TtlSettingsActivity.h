// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "apps/AppIcon.h"
#include "apps/AppPrefs.h"
#include "apps/TtlSleepSync.h"
#include "tta/TtaRegistry.h"

// Settings > Teeny Tiny Library (TTL layer; the Settings list adds this one row). Everything settings-like for TTL
// and its apps lives here, never inside an app. Groups, split by a gap: One Sync and Check for update; Apps and Home
// screen (widgets per app, default on); Sync on sleep; Upload system files; Account (pair / sign out) and Server.
// Network rows start their job on the full-page TTL Sync runner.
class TtlSettingsActivity final : public UiListActivity {
 public:
  // widgetsOnly (0.20.3): opened from the TTL page's "Home screen" row; shows only the widget toggles.
  TtlSettingsActivity(GfxRenderer& renderer, MappedInputManager& input, bool widgetsOnly = false)
      : UiListActivity("TtlSettings", renderer, input), widgetsOnly_(widgetsOnly) {}

 private:
  enum Row : uint8_t { kOneSync, kUpdate, kApps, kHome, kSleepSync, kUpload, kAccount, kServer, kRows };

  void onEnter() override;
  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  void openWidgets();
  void editServer();
  void confirmSignOut();

  bool widgets_ = false;
  const bool widgetsOnly_;           // the Home screen > Widgets list
  std::vector<tta::AppEntry> apps_;  // apps that can show a widget (net.fetch feed apps)
  apps::AppIconSet icons_;
  apps::AppPrefs prefs_;
  std::vector<freeink::ui::ListItem> rows_;
  apps::sleepsync::Prefs sleepPrefs_;  // loaded on the main loop, drawn by the render task
  char sleepHint_[16] = {};            // "Every 12 h"
  std::string accountValue_;           // row values, kept alive for the render task
  std::string serverValue_;
};
