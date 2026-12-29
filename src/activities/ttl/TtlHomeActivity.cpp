// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "TtlHomeActivity.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

#include "CrossPointSettings.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/ttl/TtlRollbackActivity.h"
#include "activities/ttl/TtlSyncActivity.h"
#include "apps/AppIcon.h"
#include "apps/HomeLayout.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncStore.h"

namespace {

constexpr const char* kLastSyncPath = "/TTL/System/Out/last-sync.txt";
constexpr int kCardTop = 108;
constexpr int kCardHeight = 124;
constexpr int kRowsTop = 250;
constexpr int kRowHeight = 104;
constexpr int kRowGap = 12;

apps::HomeRect actionRect(int screenWidth, int side, int index) {
  return apps::HomeRect{side, kRowsTop + index * (kRowHeight + kRowGap), screenWidth - 2 * side, kRowHeight};
}

std::string lastSyncText() {
  std::string raw;
  if (!Storage.readFileToString("TTL", kLastSyncPath, 32, raw)) return "Last sync: never";
  const long long epoch = std::atoll(raw.c_str());
  if (epoch < 1700000000LL) return "Last sync: never";
  const time_t at = static_cast<time_t>(epoch);
  struct tm local{};
  localtime_r(&at, &local);
  char buf[40];
  if (SETTINGS.clockFormat == 1) {
    std::strftime(buf, sizeof(buf), "Last sync %H:%M", &local);
  } else {
    std::strftime(buf, sizeof(buf), "Last sync %I:%M %p", &local);
  }
  return buf;
}

}  // namespace

void ttlNoteSyncDone() {
  const time_t now = time(nullptr);
  if (now < 1700000000) return;
  HalFile file;
  if (!Storage.openFileForWrite("TTL", kLastSyncPath, file)) return;
  const std::string text = std::to_string(static_cast<long long>(now));
  file.write(text.data(), text.size());
  file.close();
}

void TtlHomeActivity::onEnter() {
  Activity::onEnter();
  focus_ = 1;  // One Sync, as before; Up/Down can also reach the device card
  requestUpdate();
}

void TtlHomeActivity::openPairing() {
  if (auto sync = makeUniqueNoThrow<TtlSyncActivity>(renderer, mappedInput, "", false, TtlSyncActivity::kJobPair)) {
    startActivityForResult(std::move(sync), [this](const ActivityResult&) { requestUpdate(); });
  }
}

void TtlHomeActivity::activate(const int index) {
  const uint8_t job = apps::ttlHomeActionJob(index);
  if (job != 0) {
    if (auto sync = makeUniqueNoThrow<TtlSyncActivity>(renderer, mappedInput, "", false, job)) {
      startActivityForResult(std::move(sync), [this](const ActivityResult&) { requestUpdate(); });
    }
    return;
  }
  if (index == static_cast<int>(apps::TtlHomeAction::Rollback)) {
    if (auto rollback = makeUniqueNoThrow<TtlRollbackActivity>(renderer, mappedInput)) {
      startActivityForResult(std::move(rollback), [this](const ActivityResult&) { requestUpdate(); });
    }
  }
}

void TtlHomeActivity::loop() {
  using Button = MappedInputManager::Button;
  if (mappedInput.wasReleased(Button::Back)) {
    activityManager.goHome(HomeMenuItem::TTL);
    return;
  }
  if (mappedInput.hasTouch()) {
    int tx = 0;
    int ty = 0;
    if (mappedInput.wasScreenTapped(tx, ty)) {
      const auto& metrics = UITheme::getInstance().getMetrics();
      if (ty < metrics.headerHeight + metrics.topPadding && tx < renderer.getScreenWidth() / 3) {
        activityManager.goHome(HomeMenuItem::TTL);
        return;
      }
      const int side = metrics.contentSidePadding;
      const int width = renderer.getScreenWidth();
      if (tx >= side && tx < width - side && ty >= kCardTop && ty < kCardTop + kCardHeight) {
        focus_ = 0;
        haptic_feedback::touchAction();
        openPairing();
        return;
      }
      for (int i = 0; i < kActions; ++i) {
        if (actionRect(width, side, i).contains(tx, ty)) {
          focus_ = i + 1;
          haptic_feedback::touchAction();
          activate(i);
          return;
        }
      }
    }
  }
  const auto swipe = mappedInput.wasSwipe();
  const int dir =
      mappedInput.wasReleased(Button::NavNext) || swipe == MappedInputManager::SwipeDir::Up
          ? 1
          : (mappedInput.wasReleased(Button::NavPrevious) || swipe == MappedInputManager::SwipeDir::Down ? -1 : 0);
  if (dir != 0) {
    focus_ = apps::homeStepFocus(focus_, kSlots, dir);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(Button::Confirm)) {
    if (focus_ == 0) {
      openPairing();
    } else {
      activate(focus_ - 1);
    }
  }
}

void TtlHomeActivity::drawStatusCard(const int x, const int y, const int w, const int h) const {
  renderer.drawRoundedRect(x, y, w, h, 2, 12, true);
  const bool paired = TTL_STORE.hasToken();
  std::string line1;
  if (!paired) {
    line1 = "Not paired";
  } else if (TTL_STORE.userDisplay().empty()) {
    line1 = "Paired";
  } else {
    line1 = "Paired: " + TTL_STORE.userDisplay();
  }
  const int textX = x + 76;
  const int textW = x + w - 40 - textX;
  renderer.drawText(UI_12_FONT_ID, textX, y + 14,
                    renderer.truncatedText(UI_12_FONT_ID, line1.c_str(), textW, EpdFontFamily::BOLD).c_str(), true,
                    EpdFontFamily::BOLD);
  const std::string line2 =
      std::string(BoardConfig::isX4Pro() ? "X4 Pro" : "X4") + "  \xC2\xB7  Firmware v" + ttl::kVersionNumber;
  renderer.drawText(UI_10_FONT_ID, textX, y + 52, line2.c_str(), true);
  const std::string line3 = lastSyncText();
  renderer.drawText(UI_10_FONT_ID, textX, y + 84, line3.c_str(), true);
  // Device glyph: a small outlined reader.
  const int dx = x + 24;
  const int dy = y + (h - 48) / 2;
  renderer.drawRoundedRect(dx, dy, 34, 48, 2, 4, true);
  renderer.drawLine(dx + 13, dy + 42, dx + 21, dy + 42, true);
  // Status dot, filled when paired.
  const int cx = x + w - 26;
  const int cy = y + 28;
  if (paired) {
    renderer.fillRoundedRect(cx - 7, cy - 7, 14, 14, 7, Color::Black);
  } else {
    renderer.drawRoundedRect(cx - 7, cy - 7, 14, 14, 2, 7, true);
  }
}

void TtlHomeActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int side = metrics.contentSidePadding;
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, "Teeny Tiny Library", nullptr,
                 true);
  if (focus_ == 0 && !mappedInput.hasTouch()) {
    GUI.drawHomeStyleSelection(renderer, Rect{side, kCardTop, width - 2 * side, kCardHeight});
  }
  drawStatusCard(side, kCardTop, width - 2 * side, kCardHeight);

  static constexpr const char* kTitles[kActions] = {"One Sync", "Check Firmware Update", "Check App Updates",
                                                    "Rollback Firmware"};
  const std::string current = std::string("Current: v") + ttl::kVersionNumber;
  const char* subs[kActions] = {"Sync books, news, blogs & magazine", current.c_str(), "News, Blogs, Magazine",
                                "Switch to a previous version"};
  for (int i = 0; i < kActions; ++i) {
    const apps::HomeRect r = actionRect(width, side, i);
    if (i + 1 == focus_ && !mappedInput.hasTouch()) {
      GUI.drawHomeStyleSelection(renderer, Rect{r.x, r.y, r.w, r.h});
    }
    renderer.drawRoundedRect(r.x, r.y, r.w, r.h, 2, 12, true);
    const uint8_t* icons[kActions] = {apps::builtinIcon("Wifi"), apps::builtinIcon("Book"),
                                      apps::builtinIcon("Library"), apps::kTtlIcon};
    apps::drawBoxedIcon(renderer, r.x + 14, r.y + (r.h - apps::kIconBox) / 2, icons[i],
                        i + 1 == focus_ && !mappedInput.hasTouch());
    renderer.drawText(UI_12_FONT_ID, r.x + 78, r.y + 20, kTitles[i], true, EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, r.x + 78, r.y + 58, subs[i], true);
  }
  if (!mappedInput.hasTouch()) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
