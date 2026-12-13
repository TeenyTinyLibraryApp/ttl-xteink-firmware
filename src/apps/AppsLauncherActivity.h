// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <vector>

#include "activities/UiListActivity.h"
#include "apps/AppIcon.h"
#include "tta/TtaRegistry.h"

// Home 2 > Apps: the installed TTA apps (icon + name), read-only. Confirm opens one; Back goes Home. Everything
// settings-like (sync, update, remove) stays in Settings > Teeny Tiny Library > Apps.
class AppsLauncherActivity final : public UiListActivity {
 public:
  AppsLauncherActivity(GfxRenderer& renderer, MappedInputManager& input)
      : UiListActivity("AppsLauncher", renderer, input) {}
  void onEnter() override;

 private:
  int listCount() const override;
  const char* headerTitle() const override { return "Apps"; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  std::vector<tta::AppEntry> apps_;
  apps::AppIconSet icons_;
  std::vector<freeink::ui::ListItem> rows_;
};
