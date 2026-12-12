// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaAppsSettingsActivity.h"

#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <string>

#include "activities/ActivityManager.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

void TtaAppsSettingsActivity::onEnter() {
  reload();
  UiListActivity::onEnter();
  if (onlyApp_.empty()) return;
  const auto it =
      std::find_if(apps_.begin(), apps_.end(), [this](const tta::AppEntry& entry) { return onlyApp_ == entry.id; });
  if (it != apps_.end()) openApp(static_cast<int>(it - apps_.begin()));
}

void TtaAppsSettingsActivity::reload() {
  apps_ = tta::scanApps();
  prefs_ = apps::loadPrefs();
  if (app_ >= static_cast<int>(apps_.size())) app_ = -1;
}

int TtaAppsSettingsActivity::listCount() const {
  if (app_ < 0) return static_cast<int>(apps_.size());
  return apps_[static_cast<size_t>(app_)].canFetch ? 4 : 2;
}

const char* TtaAppsSettingsActivity::headerTitle() const {
  return app_ < 0 ? "Apps Settings" : apps_[static_cast<size_t>(app_)].name;
}

TtaAppsSettingsActivity::Row TtaAppsSettingsActivity::appRow(const int index) const {
  static constexpr Row kFetchRows[] = {kPin, kSync, kSyncNow, kRemove};
  if (apps_[static_cast<size_t>(app_)].canFetch) return kFetchRows[index];
  return index == 0 ? kPin : kRemove;
}

void TtaAppsSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  rows_.assign(static_cast<size_t>(listCount()), fui::ListItem{});
  for (int i = 0; i < listCount(); ++i) {
    fui::ListItem& row = rows_[static_cast<size_t>(i)];
    row.actionValue = static_cast<int16_t>(i);
    if (app_ < 0) {
      const apps::AppPref* pref = apps::findPref(prefs_, apps_[static_cast<size_t>(i)].id);
      row.label = apps_[static_cast<size_t>(i)].name;
      row.value = pref && pref->pin ? "On Home" : nullptr;
      continue;
    }
    const apps::AppPref* pref = apps::findPref(prefs_, apps_[static_cast<size_t>(app_)].id);
    switch (appRow(i)) {
      case kPin:
        row.label = "Pin to Home";
        row.toggle = true;
        row.toggleChecked = pref && pref->pin;
        break;
      case kSync:
        row.label = "In One Sync";
        row.toggle = true;
        row.toggleChecked = !pref || pref->sync;
        break;
      case kSyncNow:
        row.label = "Sync this app now";
        break;
      case kRemove:
        row.label = "Remove app";
        break;
    }
  }
  fui::ListProps props;
  props.items = rows_.data();
  props.count = listCount();
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void TtaAppsSettingsActivity::openApp(const int index) {
  listSelected_ = index;
  app_ = index;
  moveSelectionTo(0);
  requestUpdate();
}

void TtaAppsSettingsActivity::onBackButton() {
  if (app_ < 0 || !onlyApp_.empty()) {
    finish();
    return;
  }
  app_ = -1;
  moveSelectionTo(listSelected_);
  requestUpdate();
}

void TtaAppsSettingsActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  if (app_ < 0) return openApp(index);
  const char* id = apps_[static_cast<size_t>(app_)].id;
  const apps::AppPref* pref = apps::findPref(prefs_, id);
  switch (appRow(index)) {
    case kPin:
      if (!apps::setPinned(prefs_, id, !(pref && pref->pin))) return;  // Home is full: the toggle stays off
      break;
    case kSync:
      if (apps::AppPref* row = apps::prefOf(prefs_, id)) row->sync = !row->sync;
      break;
    case kSyncNow:
      activityManager.goToAppFetch(id);  // the fetch run; the device restarts into the app after it
      return;
    case kRemove:
      return confirmRemove();
  }
  apps::savePrefs(prefs_);
  requestUpdate();
}

void TtaAppsSettingsActivity::confirmRemove() {
  const tta::AppEntry& entry = apps_[static_cast<size_t>(app_)];
  const std::string id(entry.id);
  auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Remove app?", std::string(entry.name) + " (saved data is kept until the next sync)",
      tr(STR_CANCEL), "Remove");
  if (!confirmation) {
    LOG_ERR("TTA", "OOM: remove confirmation");
    return;
  }
  startActivityForResult(std::move(confirmation), [this, id](const ActivityResult& result) {
    if (!result.isCancelled && tta::uninstallApp(id)) {
      apps::AppPrefs prefs = apps::loadPrefs();
      apps::forgetApp(prefs, id, /*markRemoved=*/true);  // the next sync reports it; the portal stops sending it
      apps::savePrefs(prefs);
      app_ = -1;
      if (!onlyApp_.empty()) return finish();  // the gear's app is gone: back to the Apps page
    }
    reload();
    moveSelectionTo(0);
    requestUpdate();
  });
}
