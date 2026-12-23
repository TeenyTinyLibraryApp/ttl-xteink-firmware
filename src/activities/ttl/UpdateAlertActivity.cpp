// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "activities/ttl/UpdateAlertActivity.h"

#include <GfxRenderer.h>
#include <Memory.h>

#include <algorithm>
#include <utility>
#include <vector>

#include "HalDisplay.h"
#include "activities/ActivityManager.h"
#include "activities/ttl/TtlSyncActivity.h"
#include "apps/AppIcon.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlSystemFiles.h"
#if TTA_ENABLED
#include "tta/TtaRegistry.h"
#endif

namespace {
enum Choice { kUpdate = UpdateAlertActivity::kUpdateNow, kLater, kIgnore };
std::vector<std::string> snoozedLines;  // "Later" until restart; a few short lines at most
}  // namespace

UpdateAlertActivity::UpdateAlertActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ttl::TtlUpdate update,
                                         std::string name, const bool openApp)
    : Activity("UpdateAlert", renderer, mappedInput),
      update_(std::move(update)),
      name_(std::move(name)),
      title_(name_ + " " + update_.version),
      openApp_(openApp) {}

std::unique_ptr<UpdateAlertActivity> UpdateAlertActivity::forApp(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                                 const std::string& appId) {
#if TTA_ENABLED
  if (!ttl::ttlHasPendingUpdate('A')) return nullptr;
  const std::vector<ttl::TtlUpdate> updates = ttl::ttlPendingUpdates();
  const ttl::TtlUpdate* update = ttl::ttlFindUpdate(updates, 'A', appId);
  tta::Manifest manifest;
  if (!update || snoozed(*update) || !tta::readManifest(appId, manifest)) return nullptr;
  return makeUniqueNoThrow<UpdateAlertActivity>(renderer, mappedInput, *update, manifest.name, true);
#else
  return nullptr;
#endif
}

bool UpdateAlertActivity::snoozed(const ttl::TtlUpdate& update) {
  return std::find(snoozedLines.begin(), snoozedLines.end(), ttl::ttlIgnoreLine(update)) != snoozedLines.end();
}

void UpdateAlertActivity::startAppUpdate(const ttl::TtlUpdate& update) {
  ttl::ttlPinApp(update.id, update.build);
  activityManager.goToTtlSync(TtlSyncActivity::kJobAppUpdate);
}

void UpdateAlertActivity::onEnter() {
  Activity::onEnter();
  icon_ = update_.kind == 'A' ? apps::appIcon(update_.id.c_str(), nullptr, iconBits_) : apps::kTtlIcon;
  static const char* const kOptions[] = {"Update", "Later", "Ignore this version"};
  popup_.showMessage(title_.c_str(), update_.notes.empty() ? "A new version is ready." : update_.notes.c_str(),
                     kOptions, 3, 0, [this](const int idx) { done(idx); });
  requestUpdate(true);
}

void UpdateAlertActivity::done(const int action) {
  if (action == kIgnore) ttl::ttlIgnoreUpdate(update_);
  if (action == kLater && !snoozed(update_) && snoozedLines.size() < 8) {
    snoozedLines.push_back(ttl::ttlIgnoreLine(update_));
  }
  if (openApp_) {  // opened from Home: no caller to return to
    if (action == kUpdate) return startAppUpdate(update_);
#if TTA_ENABLED
    return activityManager.goToTtaApp(update_.id);
#endif
  }
  ActivityResult result;
  result.isCancelled = action != kUpdate;
  result.data = MenuResult{action};
  setResult(std::move(result));
  finish();
}

void UpdateAlertActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  apps::drawIconName(renderer, UI_12_FONT_ID, 0, metrics.topPadding + metrics.verticalSpacing,
                     renderer.getScreenWidth(), icon_, name_.c_str(), /*centred=*/true);
  if (popup_.processRender(renderer, mappedInput)) return;
  renderer.displayBuffer(HalDisplay::RefreshMode::FAST_REFRESH);
}

void UpdateAlertActivity::loop() {
  if (popup_.handleInput(mappedInput, [this] {
        if (popup_.isActive()) requestUpdate();
      }))
    return;
  done(kLater);  // Back or a tap outside
}
