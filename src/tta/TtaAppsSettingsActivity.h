// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <array>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "apps/AppIcon.h"
#include "apps/AppPrefs.h"
#include "tta/TtaRegistry.h"
#include "ttl/TtlSyncCore.h"

// Settings > Teeny Tiny Library > Apps: every installed app (icon, name, a gear at the right edge), then
// "Install N waiting" when .tta packages wait in the SD inbox. Confirm opens one app's settings, under a
// header line with its icon and name: Keep on Home (dock order), In One Sync and Sync this app now
// (net.fetch apps), Update (an offer waits), Remove app (last, confirmed). A device Remove is marked in
// apps.tsv so the next sync tells the portal and does not install the app again. Apps themselves only read.
class TtaAppsSettingsActivity final : public UiListActivity {
 public:
  TtaAppsSettingsActivity(GfxRenderer& renderer, MappedInputManager& input)
      : UiListActivity("TtaAppsSettings", renderer, input) {}
  void onEnter() override;

 private:
  enum Row : uint8_t { kPin, kSync, kSyncNow, kUpdate, kRemove };

  int listCount() const override;
  const char* headerTitle() const override { return "Apps"; }
  void drawChrome() override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  void reload();
  void openApp(int index);
  void installInbox();
  void confirmRemove();
  const ttl::TtlUpdate* updateOf(const char* id) const;
  const char* statusOf(const tta::AppEntry& entry) const;  // list subtitle, or nullptr

  std::vector<tta::AppEntry> apps_;
  apps::AppIconSet icons_;
  apps::AppPrefs prefs_;
  std::vector<ttl::TtlUpdate> updates_;
  std::vector<freeink::ui::ListItem> rows_;
  std::vector<Row> actions_;  // the open app's rows
  std::string inboxLabel_;    // "Install N waiting"
  std::string inboxNote_;     // the last install's report
  uint8_t inbox_ = 0;
  int app_ = -1;  // -1 = the list of apps
  int listSelected_ = 0;
};
