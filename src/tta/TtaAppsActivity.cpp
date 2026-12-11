// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaAppsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <string>

#include "activities/ttl/UpdateAlertActivity.h"
#include "apps/AppRegistry.h"
#include "apps/AppTile.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaAppActivity.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr unsigned long kLongPressMs = 500;  // same hold as the built-in lists
constexpr char kPinMark[] = " \xE2\x80\xA2";

}  // namespace

void TtaAppsActivity::onEnter() {
  Activity::onEnter();
  rescan();
}

void TtaAppsActivity::rescan() {
  {
    RenderLock lock(*this);
    apps_ = tta::scanApps();
    icons_.assign(apps_.size(), {});
    iconSlots_.assign(apps_.size(), nullptr);
    for (size_t i = 0; i < apps_.size(); ++i) {
      if (tta::readIcon(apps_[i].id, icons_[i].data())) iconSlots_[i] = icons_[i].data();
    }
    prefs_ = apps::loadPrefs();
    inbox_ = tta::inboxCount();
    updates_ = ttl::ttlPendingUpdates();
    selected_ = std::min(selected_, rowCount() - 1);
  }
  requestUpdate();
}

int TtaAppsActivity::rowCount() const { return 1 + static_cast<int>(apps_.size()) + (inbox_ > 0 ? 1 : 0); }

int TtaAppsActivity::appAt(const int row) const {
  return row >= 1 && row <= static_cast<int>(apps_.size()) ? row - 1 : -1;
}

std::string TtaAppsActivity::rowLabel(const int row) const {
  const int index = appAt(row);
  if (row == 0) return "One Sync";
  if (index < 0) return "Install " + std::to_string(inbox_) + " waiting";
  const tta::AppEntry& app = apps_[static_cast<size_t>(index)];
  const apps::AppPref* pref = apps::findPref(prefs_, app.id);
  std::string mark = pref && pref->pin ? kPinMark : "";
  if (ttl::ttlFindUpdate(updates_, 'A', app.id)) mark += " *";  // update alert: open the app to see it
  if (app.status == tta::AppStatus::NeedsUpdate) mark += " (needs update)";
  if (app.status == tta::AppStatus::TooBig) mark += " (too big)";
  char label[80];
  apps::tileLabel(label, sizeof(label), app.name, pref ? apps::shownBadge(*pref, tta::engine::today()) : 0,
                  mark.c_str());
  return label;
}

void TtaAppsActivity::open() {
  const tta::AppEntry& app = apps_[static_cast<size_t>(appAt(selected_))];
  const ttl::TtlUpdate* update = ttl::ttlFindUpdate(updates_, 'A', app.id);
  if (update && (app.status != tta::AppStatus::Ok || !UpdateAlertActivity::snoozed(*update))) {
    auto alert = makeUniqueNoThrow<UpdateAlertActivity>(renderer, mappedInput, *update, std::string(app.name));
    if (alert) {
      const ttl::TtlUpdate chosen = *update;
      startActivityForResult(std::move(alert), [this, chosen](const ActivityResult& result) {
        if (!result.isCancelled) return UpdateAlertActivity::startAppUpdate(chosen);
        updates_ = ttl::ttlPendingUpdates();
        launch();  // Later / Ignore: carry on into the app
      });
      return;
    }
  }
  launch();
}

void TtaAppsActivity::launch() {
  const tta::AppEntry& app = apps_[static_cast<size_t>(appAt(selected_))];
  if (app.status != tta::AppStatus::Ok) return;
  auto activity = makeUniqueNoThrow<TtaAppActivity>(renderer, mappedInput, std::string(app.id));
  if (!activity) {
    LOG_ERR("TTA", "OOM: app screen");
    return;
  }
  {
    RenderLock lock(*this);
    std::vector<tta::AppEntry>().swap(apps_);  // give the list's heap to the VM
    decltype(icons_)().swap(icons_);
    std::vector<const uint8_t*>().swap(iconSlots_);
    apps::AppPrefs().swap(prefs_);
    std::vector<ttl::TtlUpdate>().swap(updates_);
  }
  startActivityForResult(std::move(activity), [this](const ActivityResult&) { rescan(); });
}

void TtaAppsActivity::togglePin() {
  const tta::AppEntry& app = apps_[static_cast<size_t>(appAt(selected_))];
  const apps::AppPref* pref = apps::findPref(prefs_, app.id);
  const bool pin = !(pref && pref->pin);
  if (!apps::setPinned(prefs_, app.id, pin)) {
    status_ = "Home has 4 pins. Unpin one first.";
  } else {
    status_ = apps::savePrefs(prefs_) ? (pin ? "Pinned to Home" : "Unpinned") : "Could not save";
  }
  requestUpdate();
}

void TtaAppsActivity::installInbox() {
  {
    RenderLock lock(*this);
    std::vector<tta::AppEntry>().swap(apps_);  // the installer needs the heap
    decltype(icons_)().swap(icons_);
    std::vector<const uint8_t*>().swap(iconSlots_);
    status_ = "Installing...";
  }
  const tta::InboxReport report = tta::installInbox();
  status_ = report.message;
  rescan();
}

void TtaAppsActivity::loop() {
  if (mappedInput.wasHomeGesture() || mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome();
    return;
  }
  const int index = appAt(selected_);
  const bool split = index >= 0 && apps_[static_cast<size_t>(index)].canFetch;
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    const bool longPress = mappedInput.getHeldTime() >= kLongPressMs;
    if (selected_ == 0) {
      activityManager.goToTtlSync(1);
    } else if (index < 0) {
      installInbox();
    } else if (longPress) {
      togglePin();
    } else if (split && syncHalf_) {
      activityManager.goToAppFetch(apps_[static_cast<size_t>(index)].id);
    } else {
      open();
    }
    return;
  }
  if (split && (mappedInput.wasReleased(MappedInputManager::Button::Left) ||
                mappedInput.wasReleased(MappedInputManager::Button::Right))) {
    syncHalf_ = mappedInput.wasReleased(MappedInputManager::Button::Right);
    requestUpdate();
    return;
  }
  const int count = rowCount();
  const auto step = [this, count](const int direction) {
    selected_ = (selected_ + direction + count) % count;
    syncHalf_ = false;
    status_.clear();
    requestUpdate();
  };
  buttonNavigator_.onPressAndContinuous({MappedInputManager::Button::Down}, [&step] { step(1); });
  buttonNavigator_.onPressAndContinuous({MappedInputManager::Button::Up}, [&step] { step(-1); });
}

void TtaAppsActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, "Apps");
  const int top = metrics.topPadding + metrics.headerHeight;
  const int count = rowCount();
  const Rect area{0, top, width, renderer.getScreenHeight() - top - metrics.buttonHintsHeight};
  const int rowsFit =
      std::max(1, (area.height - metrics.verticalSpacing) / (metrics.menuRowHeight + metrics.menuSpacing));
  const int visible = std::min(count, rowsFit);
  const int first = std::clamp(selected_ - visible + 1, 0, count - visible);
  const auto iconOf = [this](const int row) {
    const int index = appAt(row);
    if (row == 0) return Wifi;
    if (index < 0) return Folder;
    return iconSlots_[static_cast<size_t>(index)] ? apps::iconSlot(static_cast<size_t>(index), Blocks)
                                                  : apps::builtinIcon(apps_[static_cast<size_t>(index)].icon);
  };
  {
    const apps::IconSlots lent(iconSlots_.data(), iconSlots_.size());
    GUI.drawButtonMenu(
        renderer, area, visible, selected_ - first, [this, first](const int i) { return rowLabel(first + i); },
        [&iconOf, first](const int i) { return iconOf(first + i); });
    for (int i = 0; i < visible; ++i) {
      const int index = appAt(first + i);
      if (index < 0 || !apps_[static_cast<size_t>(index)].canFetch) continue;
      const std::string label = rowLabel(first + i);
      GUI.drawSplitMenuRow(renderer, area, i, selected_ - first, visible, label.c_str(), "Sync",
                           !(syncHalf_ && first + i == selected_), iconOf(first + i), Wifi);
    }
  }
  if (!status_.empty()) {
    const int statusY = renderer.getScreenHeight() - metrics.buttonHintsHeight - 30;
    renderer.drawText(
        SMALL_FONT_ID, metrics.contentSidePadding, statusY,
        renderer.truncatedText(SMALL_FONT_ID, status_.c_str(), width - 2 * metrics.contentSidePadding).c_str());
  }
  const int index = appAt(selected_);
  const bool split = index >= 0 && apps_[static_cast<size_t>(index)].canFetch;
  const auto labels = mappedInput.mapLabels(tr(STR_BACK),
                                            selected_ == 0 ? "Sync"
                                            : index < 0    ? "Install"
                                                           : "Open",
                                            split ? "App" : "", split ? "Sync" : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
