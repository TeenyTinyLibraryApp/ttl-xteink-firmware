// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "apps/TtlSleepSync.h"

// Settings > Teeny Tiny Library > Sync on sleep: toggles "Before sleep" and "While asleep", the "Every"
// interval (2/4/8/12 h; only while "While asleep" is on, since a 1-bit panel cannot grey a row) and the
// "Last sleep sync" info row. Same list rows and toggles as the Apps settings; each change is saved at once.
class TtlSleepSyncSettingsActivity final : public UiListActivity {
 public:
  TtlSleepSyncSettingsActivity(GfxRenderer& renderer, MappedInputManager& input)
      : UiListActivity("TtlSleepSyncSettings", renderer, input) {}
  void onEnter() override;

 private:
  enum Row : uint8_t { kBefore, kWhile, kEvery, kLast };

  int listCount() const override { return static_cast<int>(actions_.size()); }
  const char* headerTitle() const override { return "Sync on sleep"; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void layout();  // actions_ from prefs_

  apps::sleepsync::Prefs prefs_;
  std::vector<Row> actions_;
  std::vector<freeink::ui::ListItem> rows_;
  char every_[8] = {};
  char last_[16] = {};
};
