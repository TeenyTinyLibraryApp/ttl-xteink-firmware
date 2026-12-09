// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaAppsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

#include "activities/ttl/UpdateAlertActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaAppActivity.h"
#include "ttl/TtlSystemFiles.h"

namespace {

struct IconName {
  const char* name;
  UIIcon icon;
};
// Icons the theme menu row has art for (others fall back to Blocks).
constexpr IconName kIcons[] = {{"Book", Book},         {"Recent", Recent},     {"Folder", Folder}, {"Library", Library},
                               {"Bookmark", Bookmark}, {"Settings", Settings}, {"Wifi", Wifi}};

// Manifest icon name -> built-in icon (Blocks when unknown or missing).
UIIcon iconFor(const char* name) {
  const auto it = std::find_if(std::begin(kIcons), std::end(kIcons),
                               [name](const IconName& entry) { return std::string_view(name) == entry.name; });
  return it == std::end(kIcons) ? Blocks : it->icon;
}

std::string rowLabel(const tta::AppEntry& app, const bool update) {
  std::string label(app.name);
  label.append(" ").append(app.version);
  if (update) label += " *";  // update alert: open the app to see it
  if (app.status == tta::AppStatus::NeedsUpdate) label += " (needs update)";
  if (app.status == tta::AppStatus::TooBig) label += " (too big)";
  return label;
}

}  // namespace

void TtaAppsActivity::onEnter() {
  Activity::onEnter();
  rescan();
}

void TtaAppsActivity::rescan() {
  {
    RenderLock lock(*this);
    apps_ = tta::scanApps();
    inbox_ = tta::inboxCount();
    updates_ = ttl::ttlPendingUpdates();
    selected_ = std::min(selected_, std::max(0, static_cast<int>(apps_.size()) - 1));
  }
  requestUpdate();
}

void TtaAppsActivity::open() {
  const tta::AppEntry& app = apps_[static_cast<size_t>(selected_)];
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
  const tta::AppEntry& app = apps_[static_cast<size_t>(selected_)];
  if (app.status != tta::AppStatus::Ok) return;
  auto activity = makeUniqueNoThrow<TtaAppActivity>(renderer, mappedInput, std::string(app.id));
  if (!activity) {
    LOG_ERR("TTA", "OOM: app screen");
    return;
  }
  {
    RenderLock lock(*this);
    std::vector<tta::AppEntry>().swap(apps_);  // give the list's heap to the VM
    std::vector<ttl::TtlUpdate>().swap(updates_);
  }
  startActivityForResult(std::move(activity), [this](const ActivityResult&) { rescan(); });
}

void TtaAppsActivity::installInbox() {
  {
    RenderLock lock(*this);
    std::vector<tta::AppEntry>().swap(apps_);  // the installer needs the heap
    status_ = "Installing...";
  }
  const tta::InboxReport report = tta::installInbox();
  status_ = report.message;
  rescan();
}

void TtaAppsActivity::confirmRemove() {
  const tta::AppEntry& app = apps_[static_cast<size_t>(selected_)];
  const std::string id(app.id);
  auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Remove app?", std::string(app.name) + " (saved data is kept until the next sync)",
      tr(STR_CANCEL), "Remove");
  if (!confirmation) {
    LOG_ERR("TTA", "OOM: remove confirmation");
    return;
  }
  startActivityForResult(std::move(confirmation), [this, id](const ActivityResult& result) {
    if (!result.isCancelled) tta::uninstallApp(id);
    rescan();
  });
}

void TtaAppsActivity::loop() {
  if (mappedInput.wasHomeGesture() || mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome();
    return;
  }
  if (inbox_ > 0 && mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    installInbox();
    return;
  }
  const int count = static_cast<int>(apps_.size());
  if (count == 0) return;
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    open();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    confirmRemove();
    return;
  }
  const auto step = [this, count](const int direction) {
    selected_ = (selected_ + direction + count) % count;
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
  const int count = static_cast<int>(apps_.size());
  if (count == 0) {
    renderer.drawText(UI_10_FONT_ID, metrics.contentSidePadding, top + 40, "No apps installed.");
    if (inbox_ > 0) {
      renderer.drawText(UI_10_FONT_ID, metrics.contentSidePadding, top + 80, "Press Install for the waiting .tta.");
    }
  } else {
    const Rect area{0, top, width, renderer.getScreenHeight() - top - metrics.buttonHintsHeight};
    const int rowsFit =
        std::max(1, (area.height - metrics.verticalSpacing) / (metrics.menuRowHeight + metrics.menuSpacing));
    const int visible = std::min(count, rowsFit);
    const int first = std::clamp(selected_ - visible + 1, 0, count - visible);
    GUI.drawButtonMenu(
        renderer, area, visible, selected_ - first,
        [this, first](const int i) {
          const tta::AppEntry& app = apps_[static_cast<size_t>(first + i)];
          return rowLabel(app, ttl::ttlFindUpdate(updates_, 'A', app.id) != nullptr);
        },
        [this, first](const int i) { return iconFor(apps_[static_cast<size_t>(first + i)].icon); });
  }
  if (!status_.empty()) {
    const int statusY = renderer.getScreenHeight() - metrics.buttonHintsHeight - 30;
    renderer.drawText(
        SMALL_FONT_ID, metrics.contentSidePadding, statusY,
        renderer.truncatedText(SMALL_FONT_ID, status_.c_str(), width - 2 * metrics.contentSidePadding).c_str());
  }
  const auto labels =
      mappedInput.mapLabels(tr(STR_BACK), count ? "Open" : "", inbox_ > 0 ? "Install" : "", count ? "Remove" : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
