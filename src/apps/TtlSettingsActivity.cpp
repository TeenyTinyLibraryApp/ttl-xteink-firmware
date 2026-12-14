// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSettingsActivity.h"

#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "activities/ActivityManager.h"
#include "apps/TtlSleepSyncSettingsActivity.h"
#include "components/UITheme.h"
#include "tta/TtaAppsSettingsActivity.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncStore.h"

namespace fui = freeink::ui;

namespace {
constexpr const char* kRootLabels[] = {"One Sync", "Check for update", "Account",    "Server",
                                       "Sync on sleep", "Apps",         "Home screen", "Upload system files"};
// First row of each group after the first: a blank heading above it leaves a visible gap between groups.
constexpr bool kGroupStart[] = {false, false, true, false, true, true, false, true};
}

void TtlSettingsActivity::onEnter() {
  sleepPrefs_ = apps::sleepsync::loadPrefs();
  UiListActivity::onEnter();
}

int TtlSettingsActivity::listCount() const { return widgets_ ? static_cast<int>(apps_.size()) : kRows; }

const char* TtlSettingsActivity::headerTitle() const { return widgets_ ? "Home screen widgets" : "Teeny Tiny Library"; }

void TtlSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  rows_.assign(static_cast<size_t>(listCount()), fui::ListItem{});
  for (int i = 0; i < listCount(); ++i) {
    fui::ListItem& row = rows_[static_cast<size_t>(i)];
    row.actionValue = static_cast<int16_t>(i);
    if (!widgets_) {
      row.label = kRootLabels[i];
      if (kGroupStart[i]) row.sectionHeading = " ";
      if (i == kSleepSync) row.value = apps::sleepsync::summary(sleepPrefs_, sleepHint_, sizeof(sleepHint_));
      if (i == kAccount) row.value = TTL_STORE.hasToken() ? "Signed in" : "Pair with code";
      if (i == kUpdate) row.value = ttl::kVersionLabel;
      if (i == kServer) row.value = "teenytinylibrary.app";
      continue;
    }
    const apps::AppPref* pref = apps::findPref(prefs_, apps_[static_cast<size_t>(i)].id);
    row.icon = icons_.ref(static_cast<size_t>(i));
    row.label = apps_[static_cast<size_t>(i)].name;
    row.toggle = true;
    row.toggleChecked = !pref || pref->widget;
  }
  fui::ListProps props;
  props.items = rows_.data();
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  if (!widgets_) props.headerUnderline = false;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void TtlSettingsActivity::openWidgets() {
  apps_ = tta::scanApps();
  apps_.erase(std::remove_if(apps_.begin(), apps_.end(), [](const tta::AppEntry& entry) { return !entry.canFetch; }),
              apps_.end());
  icons_.load(apps_);
  prefs_ = apps::loadPrefs();
  widgets_ = true;
  moveSelectionTo(0);
  requestUpdate();
}

void TtlSettingsActivity::onBackButton() {
  if (!widgets_) {
    finish();
    return;
  }
  widgets_ = false;
  std::vector<tta::AppEntry>().swap(apps_);
  icons_.clear();
  apps::AppPrefs().swap(prefs_);
  moveSelectionTo(kHome);
  requestUpdate();
}

void TtlSettingsActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  if (widgets_) {
    if (apps::AppPref* pref = apps::prefOf(prefs_, apps_[static_cast<size_t>(index)].id)) {
      pref->widget = !pref->widget;
      apps::savePrefs(prefs_);
    }
    requestUpdate();
    return;
  }
  switch (static_cast<Row>(index)) {
    case kOneSync:
      activityManager.goToTtlSync(1);
      return;
    case kSleepSync: {
      auto sleep = makeUniqueNoThrow<TtlSleepSyncSettingsActivity>(renderer, mappedInput);
      if (!sleep) {
        LOG_ERR("TTL", "OOM: sync on sleep settings");
        return;
      }
      startActivityForResult(std::move(sleep), [this](const ActivityResult&) {
        sleepPrefs_ = apps::sleepsync::loadPrefs();
        requestUpdate();
      });
      return;
    }
    case kApps: {
      auto settings = makeUniqueNoThrow<TtaAppsSettingsActivity>(renderer, mappedInput);
      if (!settings) {
        LOG_ERR("TTL", "OOM: apps settings");
        return;
      }
      startActivityForResult(std::move(settings), [this](const ActivityResult&) { requestUpdate(); });
      return;
    }
    case kHome:
      openWidgets();
      return;
    case kAccount:
    case kUpdate:
    case kUpload:
    case kServer:
      activityManager.goToTtlSync();  // MOCK: each row becomes its own action in the build
      return;
    case kRows:
      return;
  }
}
