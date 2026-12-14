// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <vector>

#include "activities/UiListActivity.h"
#include "apps/AppIcon.h"
#include "apps/AppPrefs.h"
#include "apps/TtlSleepSync.h"
#include "tta/TtaRegistry.h"

// Settings > Teeny Tiny Library (TTL layer; the Settings list adds this one row). Everything settings-like
// for TTL and its apps lives here, never inside an app: One Sync, Apps, Home screen > Widgets
// (per app, default on) and Account & updates (the Teeny Tiny Library page: pairing, server, firmware).
class TtlSettingsActivity final : public UiListActivity {
 public:
  TtlSettingsActivity(GfxRenderer& renderer, MappedInputManager& input)
      : UiListActivity("TtlSettings", renderer, input) {}

 private:
  enum Row : uint8_t { kOneSync, kUpdate, kAccount, kServer, kSleepSync, kApps, kHome, kUpload, kRows };

  void onEnter() override;
  int listCount() const override;
  const char* headerTitle() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  void openWidgets();

  bool widgets_ = false;             // the Home screen > Widgets list
  std::vector<tta::AppEntry> apps_;  // apps that can show a widget (net.fetch feed apps)
  apps::AppIconSet icons_;
  apps::AppPrefs prefs_;
  std::vector<freeink::ui::ListItem> rows_;
  apps::sleepsync::Prefs sleepPrefs_;  // loaded on the main loop, drawn by the render task
  char sleepHint_[16] = {};            // "Every 12 h"
};
