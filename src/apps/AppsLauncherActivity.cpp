// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/AppsLauncherActivity.h"

#include "activities/ActivityManager.h"
#include "apps/NavPath.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

void AppsLauncherActivity::onEnter() {
  apps_ = tta::scanApps();
  icons_.load(apps_);
  UiListActivity::onEnter();
}

int AppsLauncherActivity::listCount() const { return apps_.empty() ? 1 : static_cast<int>(apps_.size()); }

void AppsLauncherActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  rows_.assign(static_cast<size_t>(listCount()), fui::ListItem{});
  if (apps_.empty()) {
    rows_[0].label = "No apps yet";
  }
  for (size_t i = 0; i < apps_.size(); ++i) {
    fui::ListItem& row = rows_[i];
    row.actionValue = static_cast<int16_t>(i);
    row.icon = icons_.ref(i);
    row.label = apps_[i].name;
    if (apps_[i].status == tta::AppStatus::NeedsUpdate) row.subtitle = "Needs a firmware update";
  }
  fui::ListProps props;
  props.items = rows_.data();
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void AppsLauncherActivity::activateIndex(const int index) {
  if (index < 0 || index >= static_cast<int>(apps_.size())) return;
  apps::navClear();  // opened from Apps: Back from the articles goes up to the app's own Home
  activityManager.goToInstalledApp(apps_[static_cast<size_t>(index)].id);
}

void AppsLauncherActivity::onBackButton() { onGoHome(HomeMenuItem::APPS); }
