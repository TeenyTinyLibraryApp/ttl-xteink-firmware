// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaAppsSettingsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <string>

#include "activities/ActivityManager.h"
#include "activities/ttl/UpdateAlertActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaInstaller.h"
#include "ttl/TtlSystemFiles.h"

namespace fui = freeink::ui;

namespace {
constexpr int kBandPad = 8;  // around the open app's icon + name line
}

void TtaAppsSettingsActivity::onEnter() {
  reload();
  UiListActivity::onEnter();
}

void TtaAppsSettingsActivity::reload() {
  apps_ = tta::scanApps();
  icons_.load(apps_);
  prefs_ = apps::loadPrefs();
  updates_ = ttl::ttlPendingUpdates();
  inbox_ = tta::inboxCount();
  inboxLabel_ = "Install " + std::to_string(inbox_) + " waiting";
  if (app_ >= static_cast<int>(apps_.size())) app_ = -1;
}

const ttl::TtlUpdate* TtaAppsSettingsActivity::updateOf(const char* id) const {
  return ttl::ttlFindUpdate(updates_, 'A', id);
}

const char* TtaAppsSettingsActivity::statusOf(const tta::AppEntry& entry) const {
  if (entry.status == tta::AppStatus::NeedsUpdate) return "Needs a firmware update";
  if (entry.status == tta::AppStatus::TooBig) return "Too big";
  return updateOf(entry.id) ? "Update ready" : nullptr;
}

int TtaAppsSettingsActivity::listCount() const {
  if (app_ < 0) return static_cast<int>(apps_.size()) + (inbox_ > 0 ? 1 : 0);
  return static_cast<int>(actions_.size());
}

void TtaAppsSettingsActivity::drawChrome() {
  UiListActivity::drawChrome();
  if (app_ < 0) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int side = metrics.contentSidePadding;
  apps::drawIconName(renderer, UI_12_FONT_ID, side, metrics.topPadding + metrics.headerHeight + kBandPad,
                     renderer.getScreenWidth() - 2 * side, icons_.ref(static_cast<size_t>(app_)).data,
                     apps_[static_cast<size_t>(app_)].name, /*centred=*/false);
}

void TtaAppsSettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int band = app_ < 0 ? 0 : apps::kIconSize + 2 * kBandPad;
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight + band),
                                                0, static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  rows_.assign(static_cast<size_t>(listCount()), fui::ListItem{});
  for (int i = 0; i < listCount(); ++i) {
    fui::ListItem& row = rows_[static_cast<size_t>(i)];
    row.actionValue = static_cast<int16_t>(i);
    if (app_ < 0) {
      if (i == static_cast<int>(apps_.size())) {  // the inbox row
        row.label = inboxLabel_.c_str();
        row.subtitle = inboxNote_.empty() ? nullptr : inboxNote_.c_str();
        continue;
      }
      const tta::AppEntry& entry = apps_[static_cast<size_t>(i)];
      row.icon = icons_.ref(static_cast<size_t>(i));
      row.label = entry.name;
      row.subtitle = statusOf(entry);
      row.valueIcon = &apps::gearRef();
      continue;
    }
    const tta::AppEntry& entry = apps_[static_cast<size_t>(app_)];
    const apps::AppPref* pref = apps::findPref(prefs_, entry.id);
    switch (actions_[static_cast<size_t>(i)]) {
      case kPin:
        row.label = "Keep on Home";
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
      case kUpdate: {
        const ttl::TtlUpdate* update = updateOf(entry.id);
        row.label = "Update";
        row.value = update ? update->version.c_str() : nullptr;
        break;
      }
      case kRemove:
        row.label = "Remove app";
        break;
    }
  }
  fui::ListProps props;
  props.items = rows_.data();
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void TtaAppsSettingsActivity::openApp(const int index) {
  const tta::AppEntry& entry = apps_[static_cast<size_t>(index)];
  actions_ = {kPin};
  if (entry.canFetch) actions_.insert(actions_.end(), {kSync, kSyncNow});
  if (updateOf(entry.id)) actions_.push_back(kUpdate);
  actions_.push_back(kRemove);
  listSelected_ = index;
  app_ = index;
  moveSelectionTo(0);
  requestUpdate();
}

void TtaAppsSettingsActivity::onBackButton() {
  if (app_ < 0) {
    finish();
    return;
  }
  app_ = -1;
  moveSelectionTo(listSelected_);
  requestUpdate();
}

void TtaAppsSettingsActivity::installInbox() {
  {
    RenderLock lock(*this);
    std::vector<tta::AppEntry>().swap(apps_);  // the installer needs the heap
    icons_.clear();
  }
  inboxNote_ = tta::installInbox().message;
  reload();
  requestUpdate();
}

void TtaAppsSettingsActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  if (app_ < 0) return index < static_cast<int>(apps_.size()) ? openApp(index) : installInbox();
  const char* id = apps_[static_cast<size_t>(app_)].id;
  const apps::AppPref* pref = apps::findPref(prefs_, id);
  switch (actions_[static_cast<size_t>(index)]) {
    case kPin:
      if (!apps::setPinned(prefs_, id, !(pref && pref->pin))) return;  // kMaxPins kept: the toggle stays off
      break;
    case kSync:
      if (apps::AppPref* row = apps::prefOf(prefs_, id)) row->sync = !row->sync;
      break;
    case kSyncNow:
      activityManager.goToAppFetch(id);  // the fetch run; the device restarts into the app after it
      return;
    case kUpdate:
      if (const ttl::TtlUpdate* update = updateOf(id)) UpdateAlertActivity::startAppUpdate(*update);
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
    }
    reload();
    moveSelectionTo(0);
    requestUpdate();
  });
}
