// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "activities/ttl/UpdateAlertActivity.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "HalDisplay.h"
#include "activities/ActivityManager.h"
#include "ttl/TtlSystemFiles.h"

namespace {
enum Choice { kUpdate = UpdateAlertActivity::kUpdateNow, kLater, kIgnore };
std::vector<std::string> snoozedLines;  // "Later" until restart; a few short lines at most
}  // namespace

UpdateAlertActivity::UpdateAlertActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ttl::TtlUpdate update,
                                         std::string name)
    : Activity("UpdateAlert", renderer, mappedInput),
      update_(std::move(update)),
      title_(std::move(name) + " " + update_.version) {}

bool UpdateAlertActivity::snoozed(const ttl::TtlUpdate& update) {
  return std::find(snoozedLines.begin(), snoozedLines.end(), ttl::ttlIgnoreLine(update)) != snoozedLines.end();
}

void UpdateAlertActivity::startAppUpdate(const ttl::TtlUpdate& update) {
  ttl::ttlPinApp(update.id, update.build);
  activityManager.goToTtlSync(1);
}

void UpdateAlertActivity::onEnter() {
  Activity::onEnter();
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
  ActivityResult result;
  result.isCancelled = action != kUpdate;
  result.data = MenuResult{action};
  setResult(std::move(result));
  finish();
}

void UpdateAlertActivity::render(RenderLock&&) {
  renderer.clearScreen();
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
