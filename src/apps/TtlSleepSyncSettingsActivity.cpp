// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSleepSyncSettingsActivity.h"

#include <cstdio>

#include "components/UITheme.h"

namespace fui = freeink::ui;
namespace ss = apps::sleepsync;

void TtlSleepSyncSettingsActivity::onEnter() {
  prefs_ = ss::loadPrefs();
  ss::formatLast(prefs_.lastAt, last_, sizeof(last_));
  layout();
  UiListActivity::onEnter();
}

void TtlSleepSyncSettingsActivity::layout() {
  actions_ = {kBefore, kWhile};
  if (prefs_.whileAsleep) actions_.push_back(kEvery);
  actions_.push_back(kLast);
  std::snprintf(every_, sizeof(every_), "%u h", static_cast<unsigned>(prefs_.everyHours));
}

void TtlSleepSyncSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  rows_.assign(actions_.size(), fui::ListItem{});
  for (size_t i = 0; i < actions_.size(); ++i) {
    fui::ListItem& row = rows_[i];
    row.actionValue = static_cast<int16_t>(i);
    switch (actions_[i]) {
      case kBefore:
        row.label = "Before sleep";
        row.toggle = true;
        row.toggleChecked = prefs_.beforeSleep;
        break;
      case kWhile:
        row.label = "While asleep";
        row.toggle = true;
        row.toggleChecked = prefs_.whileAsleep;
        break;
      case kEvery:
        row.label = "Every";
        row.value = every_;
        break;
      case kLast:
        row.label = "Last sleep sync";
        row.value = last_;
        row.enabled = false;  // info only
        break;
    }
  }
  fui::ListProps props;
  props.items = rows_.data();
  props.count = static_cast<uint16_t>(rows_.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void TtlSleepSyncSettingsActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  switch (actions_[static_cast<size_t>(index)]) {
    case kBefore:
      prefs_.beforeSleep = !prefs_.beforeSleep;
      break;
    case kWhile:
      prefs_.whileAsleep = !prefs_.whileAsleep;
      break;
    case kEvery:
      prefs_.everyHours = ss::nextEvery(prefs_.everyHours);
      break;
    case kLast:
      return;
  }
  app.clearTapFlash();
  ss::savePrefs(prefs_);
  layout();
  requestUpdate();
}
