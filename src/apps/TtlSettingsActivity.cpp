// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/TtlSettingsActivity.h"

#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <variant>

#include "activities/ActivityManager.h"
#include "activities/ttl/TtlSyncActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "apps/TtlSleepSyncSettingsActivity.h"
#include "components/UITheme.h"
#include "tta/TtaAppsSettingsActivity.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"

namespace fui = freeink::ui;

namespace {
constexpr const char* kRootLabels[] = {"One Sync",      "Check for update",    "Apps",    "Home screen",
                                       "Sync on sleep", "Upload system files", "Account", "Server"};
// First row of each group after the first: a blank heading above it leaves a visible gap between groups.
constexpr bool kGroupStart[] = {false, false, true, false, true, true, true, false};

// "https://host/path" -> "host/path": the server row shows where the device syncs.
std::string serverHost(std::string url) {
  const size_t scheme = url.find("://");
  if (scheme != std::string::npos) url.erase(0, scheme + 3);
  while (!url.empty() && url.back() == '/') url.pop_back();
  return url;
}
}  // namespace

void TtlSettingsActivity::onEnter() {
  sleepPrefs_ = apps::sleepsync::loadPrefs();
  UiListActivity::onEnter();
  if (widgetsOnly_) openWidgets();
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
      if (i == kAccount) {
        accountValue_ = !TTL_STORE.hasToken()             ? "Pair with code"
                        : TTL_STORE.userDisplay().empty() ? "Signed in"
                                                          : TTL_STORE.userDisplay();
        row.value = accountValue_.c_str();
      }
      if (i == kUpdate) row.value = ttl::ttlHasPendingUpdate('F') ? "New \xE2\x80\xA2" : ttl::kVersionLabel;
      if (i == kServer) {
        serverValue_ = serverHost(TTL_STORE.serverUrl());
        row.value = serverValue_.c_str();
      }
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
  if (!widgets_ || widgetsOnly_) {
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
      activityManager.goToTtlSync(TtlSyncActivity::kJobSync);
      return;
    case kUpdate:
      activityManager.goToTtlSync(TtlSyncActivity::kJobUpdate);
      return;
    case kUpload:
      activityManager.goToTtlSync(TtlSyncActivity::kJobUpload);
      return;
    case kAccount:
      if (TTL_STORE.hasToken()) {
        confirmSignOut();
      } else {
        activityManager.goToTtlSync(TtlSyncActivity::kJobPair);
      }
      return;
    case kServer:
      editServer();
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
    case kRows:
      return;
  }
}

void TtlSettingsActivity::confirmSignOut() {
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, "Sign out?", accountValue_);
  if (!confirm) {
    LOG_ERR("TTL", "OOM: sign out confirm");
    return;
  }
  startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
    if (!result.isCancelled) {
      TTL_STORE.clearSecrets();
      if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not save sign out");
    }
    requestUpdate();
  });
}

void TtlSettingsActivity::editServer() {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, "Server", TTL_STORE.serverUrl(),
                                                           ttl::kMaxServerUrl, InputType::Url);
  if (!keyboard) {
    LOG_ERR("TTL", "OOM: keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled || !std::holds_alternative<KeyboardResult>(result.data)) return;
    std::string url;
    std::string error;
    if (!ttl::ttlNormalizeServerUrl(std::get<KeyboardResult>(result.data).text, url, error)) {
      LOG_ERR("TTL", "Server URL: %s", error.c_str());
      requestUpdate();
      return;
    }
    if (url == ttl::kDefaultServerUrl) url.clear();
    TTL_STORE.setServerUrl(url);
    if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not save server");
    requestUpdate();
  });
}
