// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "TtlHomeActivity.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <variant>

#include "CrossPointSettings.h"
#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/ttl/TtlRollbackActivity.h"
#include "activities/ttl/TtlSyncActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "apps/AppIcon.h"
#include "apps/HomeLayout.h"
#include "apps/TtlSettingsActivity.h"
#include "apps/TtlSleepSync.h"
#include "apps/TtlSleepSyncSettingsActivity.h"
#include "components/PageDots.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaAppsSettingsActivity.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr const char* kLastSyncPath = "/TTL/System/Out/last-sync.txt";
constexpr int kCardTop = 104;
constexpr int kCardHeight = 96;
constexpr int kCardGap = 10;
constexpr int kRowHeight = 48;
constexpr int kRowGap = 6;
constexpr int kStride = kRowHeight + kRowGap;

// Rows under the status card, in order. Settings > Teeny Tiny Library moved here in 0.20.3 (its One Sync and
// Check for update were the same jobs as One Sync and Check Firmware Update, so they are not repeated).
enum Row : uint8_t {
  kOneSync,
  kFirmware,
  kAppUpdates,
  kRollback,
  kApps,
  kHomeScreen,
  kSleepSync,
  kUpload,
  kAccount,
  kServer,
  kRowCount
};
constexpr int kSlots = kRowCount + 1;  // slot 0 = status / pairing card

const char* rowTitle(const int row) {
  static constexpr const char* kTitles[kRowCount] = {
      "One Sync",    "Check Firmware Update", "Check App Updates",   "Rollback Firmware", "Apps",
      "Home screen", "Sync on sleep",         "Upload system files", "Account",           "Server"};
  return kTitles[row];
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

// "https://host/path" -> "host/path": the server row shows where the device syncs.
std::string serverHost(std::string url) {
  const size_t scheme = url.find("://");
  if (scheme != std::string::npos) url.erase(0, scheme + 3);
  while (!url.empty() && url.back() == '/') url.pop_back();
  return url;
}

struct Paging {
  int firstRows;  // rows on page 0 (under the card)
  int laterRows;  // rows on each later page
  int pages;
};

Paging pagingFor(const GfxRenderer& renderer, const bool touch) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int bottom = renderer.getScreenHeight() - (touch ? 8 : metrics.buttonHintsHeight) - 4;
  const int firstTop = kCardTop + kCardHeight + kCardGap;
  Paging p;
  p.firstRows = std::max(1, (bottom - firstTop + kRowGap) / kStride);
  p.laterRows = std::max(1, (bottom - kCardTop + kRowGap) / kStride);
  const int rest = std::max(0, kRowCount - p.firstRows);
  p.pages = 1 + (rest + p.laterRows - 1) / p.laterRows;
  return p;
}

int pageOfSlot(const int slot, const Paging& p) {
  if (slot <= p.firstRows) return 0;  // card + first rows
  return 1 + (slot - 1 - p.firstRows) / p.laterRows;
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
  refreshValues();
  requestUpdate();
}

void TtlHomeActivity::refreshValues() { sleepPrefs_ = apps::sleepsync::loadPrefs(); }

void TtlHomeActivity::openPairing() {
  if (auto sync = makeUniqueNoThrow<TtlSyncActivity>(renderer, mappedInput, "", false, TtlSyncActivity::kJobPair)) {
    startActivityForResult(std::move(sync), [this](const ActivityResult&) {
      refreshValues();
      requestUpdate();
    });
  }
}

void TtlHomeActivity::startSync(const uint8_t job) {
  if (auto sync = makeUniqueNoThrow<TtlSyncActivity>(renderer, mappedInput, "", false, job)) {
    startActivityForResult(std::move(sync), [this](const ActivityResult&) {
      refreshValues();
      requestUpdate();
    });
  }
}

void TtlHomeActivity::activate(const int slot) {
  if (slot == 0) {
    openPairing();
    return;
  }
  switch (static_cast<Row>(slot - 1)) {
    case kOneSync:
      startSync(TtlSyncActivity::kJobSync);
      return;
    case kFirmware:
      startSync(TtlSyncActivity::kJobUpdate);
      return;
    case kAppUpdates:
      startSync(TtlSyncActivity::kJobAppUpdate);
      return;
    case kUpload:
      startSync(TtlSyncActivity::kJobUpload);
      return;
    case kRollback:
      if (auto rollback = makeUniqueNoThrow<TtlRollbackActivity>(renderer, mappedInput)) {
        startActivityForResult(std::move(rollback), [this](const ActivityResult&) { requestUpdate(); });
      }
      return;
    case kAccount:
      if (TTL_STORE.hasToken()) {
        confirmSignOut();
      } else {
        openPairing();
      }
      return;
    case kServer:
      editServer();
      return;
    case kSleepSync:
      if (auto sleep = makeUniqueNoThrow<TtlSleepSyncSettingsActivity>(renderer, mappedInput)) {
        startActivityForResult(std::move(sleep), [this](const ActivityResult&) {
          refreshValues();
          requestUpdate();
        });
      }
      return;
    case kApps:
      if (auto settings = makeUniqueNoThrow<TtaAppsSettingsActivity>(renderer, mappedInput)) {
        startActivityForResult(std::move(settings), [this](const ActivityResult&) { requestUpdate(); });
      }
      return;
    case kHomeScreen:
      if (auto widgets = makeUniqueNoThrow<TtlSettingsActivity>(renderer, mappedInput, true)) {
        startActivityForResult(std::move(widgets), [this](const ActivityResult&) { requestUpdate(); });
      }
      return;
    case kRowCount:
      return;
  }
}

void TtlHomeActivity::confirmSignOut() {
  const std::string who = TTL_STORE.userDisplay().empty() ? "Signed in" : TTL_STORE.userDisplay();
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, "Sign out?", who);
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

void TtlHomeActivity::editServer() {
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

// Row rectangle on its page. page 0 starts under the card; later pages start at the card top.
apps::HomeRect TtlHomeActivity::slotRect(const int slot, const int page) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int side = metrics.contentSidePadding;
  const int width = renderer.getScreenWidth();
  const Paging p = pagingFor(renderer, mappedInput.hasTouch());
  if (slot == 0) return apps::HomeRect{side, kCardTop, width - 2 * side, kCardHeight};
  const int row = slot - 1;
  const int top = page == 0 ? kCardTop + kCardHeight + kCardGap : kCardTop;
  const int index = page == 0 ? row : row - p.firstRows - (page - 1) * p.laterRows;
  return apps::HomeRect{side, top + index * kStride, width - 2 * side, kRowHeight};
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
      const Paging p = pagingFor(renderer, true);
      const int page = pageOfSlot(focus_, p);
      for (int slot = 0; slot < kSlots; ++slot) {
        if (pageOfSlot(slot, p) != page) continue;
        if (slotRect(slot, page).contains(tx, ty)) {
          focus_ = slot;
          haptic_feedback::touchAction();
          activate(slot);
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
  if (mappedInput.wasReleased(Button::Confirm)) activate(focus_);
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
  const int textX = x + 70;
  const int textW = x + w - 40 - textX;
  renderer.drawText(UI_12_FONT_ID, textX, y + 8,
                    renderer.truncatedText(UI_12_FONT_ID, line1.c_str(), textW, EpdFontFamily::BOLD).c_str(), true,
                    EpdFontFamily::BOLD);
  const std::string line2 =
      std::string(BoardConfig::isX4Pro() ? "X4 Pro" : "X4") + "  \xC2\xB7  Firmware v" + ttl::kVersionNumber;
  renderer.drawText(UI_10_FONT_ID, textX, y + 40, line2.c_str(), true);
  const std::string line3 = lastSyncText();
  renderer.drawText(UI_10_FONT_ID, textX, y + 68, line3.c_str(), true);
  const int dx = x + 22;
  const int dy = y + (h - 48) / 2;
  renderer.drawRoundedRect(dx, dy, 34, 48, 2, 4, true);
  renderer.drawLine(dx + 13, dy + 42, dx + 21, dy + 42, true);
  const int cx = x + w - 26;
  const int cy = y + 26;
  if (paired) {
    renderer.fillRoundedRect(cx - 7, cy - 7, 14, 14, 7, Color::Black);
  } else {
    renderer.drawRoundedRect(cx - 7, cy - 7, 14, 14, 2, 7, true);
  }
}

const char* TtlHomeActivity::rowValue(const int row, char* buf, const size_t size) {
  switch (static_cast<Row>(row)) {
    case kFirmware:
      if (ttl::ttlHasPendingUpdate('F')) return "New \xE2\x80\xA2";
      std::snprintf(buf, size, "v%s", ttl::kVersionNumber);
      return buf;
    case kSleepSync:
      return apps::sleepsync::summary(sleepPrefs_, buf, size);
    case kAccount:
      accountValue_ = !TTL_STORE.hasToken()             ? "Pair with code"
                      : TTL_STORE.userDisplay().empty() ? "Signed in"
                                                        : TTL_STORE.userDisplay();
      return accountValue_.c_str();
    case kServer:
      serverValue_ = serverHost(TTL_STORE.serverUrl());
      return serverValue_.c_str();
    default:
      return nullptr;
  }
}

void TtlHomeActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const bool touch = mappedInput.hasTouch();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, "Teeny Tiny Library", nullptr,
                 true);
  const Paging p = pagingFor(renderer, touch);
  const int page = pageOfSlot(focus_, p);

  if (page == 0) {
    const apps::HomeRect c = slotRect(0, 0);
    if (focus_ == 0 && !touch) GUI.drawHomeStyleSelection(renderer, Rect{c.x, c.y, c.w, c.h});
    drawStatusCard(c.x, c.y, c.w, c.h);
  }

  static const uint8_t* const kIcons[kRowCount] = {nullptr};
  (void)kIcons;
  const uint8_t* icons[kRowCount] = {apps::builtinIcon("Wifi"),
                                     apps::builtinIcon("Book"),
                                     apps::builtinIcon("Library"),
                                     apps::kTtlIcon,
                                     apps::builtinIcon("Folder"),
                                     apps::builtinIcon("Settings"),
                                     apps::builtinIcon("Wifi"),
                                     apps::builtinIcon("Folder"),
                                     apps::kTtlIcon,
                                     apps::builtinIcon("Settings")};
  for (int slot = 1; slot < kSlots; ++slot) {
    if (pageOfSlot(slot, p) != page) continue;
    const int row = slot - 1;
    const apps::HomeRect r = slotRect(slot, page);
    const bool focused = slot == focus_ && !touch;
    if (focused) GUI.drawHomeStyleSelection(renderer, Rect{r.x, r.y, r.w, r.h});
    renderer.drawRoundedRect(r.x, r.y, r.w, r.h, 2, 10, true);
    const int iconY = r.y + (r.h - 32) / 2;
    if (icons[row]) renderer.drawIcon(icons[row], r.x + 14, iconY, 32);
    const int textX = r.x + 58;
    char buf[24];
    const char* value = rowValue(row, buf, sizeof(buf));
    int labelW = r.x + r.w - 14 - textX;
    if (value) {
      const int vw = renderer.getTextWidth(UI_10_FONT_ID, value);
      renderer.drawText(UI_10_FONT_ID, r.x + r.w - 14 - vw, r.y + (r.h - renderer.getLineHeight(UI_10_FONT_ID)) / 2,
                        value, true);
      labelW -= vw + 10;
    }
    renderer.drawText(UI_12_FONT_ID, textX, r.y + (r.h - renderer.getLineHeight(UI_12_FONT_ID)) / 2,
                      renderer.truncatedText(UI_12_FONT_ID, rowTitle(row), labelW, EpdFontFamily::BOLD).c_str(), true,
                      EpdFontFamily::BOLD);
  }

  if (p.pages > 1) {
    const int bottom = renderer.getScreenHeight() - (touch ? 8 : metrics.buttonHintsHeight);
    drawPageDots(renderer, 9, (kCardTop + bottom) / 2, bottom - kCardTop - 8, p.pages, page);
  }
  if (!touch) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
