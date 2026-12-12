// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"

// Settings > Teeny Tiny Library > Sync on sleep (UI mock, sleep-ui branch): toggles "Before sleep" and
// "While asleep", the "Every" interval (2/4/8/12 h, greyed while "While asleep" is off) and a
// "Last sleep sync" info row. Same list rows and toggles as the Apps settings. Actions only change the
// in-RAM prefs; nothing syncs yet.
class TtlSleepSyncSettingsActivity final : public UiListActivity {
 public:
  TtlSleepSyncSettingsActivity(GfxRenderer& renderer, MappedInputManager& input)
      : UiListActivity("TtlSleepSyncSettings", renderer, input) {}

 private:
  enum Row : uint8_t { kBefore, kWhile, kEvery, kLast, kRows };

  int listCount() const override { return kRows; }
  const char* headerTitle() const override { return "Sync on sleep"; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;

  std::vector<freeink::ui::ListItem> rows_;
  std::string every_;
};
