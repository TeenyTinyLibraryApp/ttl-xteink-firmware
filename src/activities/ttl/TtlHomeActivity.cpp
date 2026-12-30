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
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaAppsSettingsActivity.h"
#include "ttl/TtlRedesignUi.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr const char* kLastSyncPath = "/TTL/System/Out/last-sync.txt";
constexpr int kCardTop = 104;
constexpr int kCardHeight = 112;
constexpr int kIconSize = 32;
constexpr int kIconInset = 8;    // icon closer to the row edge
constexpr int kIconTextGap = 8;  // and closer to the label
constexpr int kTextInset = kIconInset + kIconSize + kIconTextGap;
constexpr int kTopSlots = 5;  // status card + Sync, Firmware, Apps, Account

enum Group : int8_t { kGroupSync, kGroupFirmware, kGroupApps, kGroupAccount, kGroupCount };

const char* groupTitle(const int group) {
  static constexpr const char* kTitles[kGroupCount] = {"Sync", "Firmware", "Apps", "Account"};
  return kTitles[group];
}

int groupRowCount(const int group) {
  static constexpr int kCounts[kGroupCount] = {3, 2, 3, 2};
  return kCounts[group];
}

const char* subTitle(const int group, const int row) {
  static constexpr const char* kSync[] = {"One Sync", "Sync on sleep", "Upload system files"};
  static constexpr const char* kFirmware[] = {"Check Firmware Update", "Rollback Firmware"};
  static constexpr const char* kApps[] = {"Installed apps", "Check App Updates", "Home screen widgets"};
  static constexpr const char* kAccount[] = {"Pairing", "Server"};
  switch (group) {
    case kGroupSync:
      return kSync[row];
    case kGroupFirmware:
      return kFirmware[row];
    case kGroupApps:
      return kApps[row];
    default:
      return kAccount[row];
  }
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

int contentBottom(const GfxRenderer& renderer, const bool touch) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return renderer.getScreenHeight() - (touch ? 12 : metrics.buttonHintsHeight) - 10;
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
  focus_ = 1;  // Sync; Up/Down can also reach the device card
  group_ = -1;
  subFocus_ = 0;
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

void TtlHomeActivity::openGroup(const int group) {
  group_ = group;
  subFocus_ = 0;
  refreshValues();
  requestUpdate();
}

void TtlHomeActivity::leaveGroup() {
  group_ = -1;
  requestUpdate();
}

void TtlHomeActivity::activateTop(const int slot) {
  if (slot == 0) {
    openGroup(kGroupAccount);  // the device card opens Account
    return;
  }
  openGroup(slot - 1);
}

void TtlHomeActivity::activateSub(const int row) {
  switch (group_) {
    case kGroupSync:
      if (row == 0) {
        startSync(TtlSyncActivity::kJobSync);
      } else if (row == 1) {
        if (auto sleep = makeUniqueNoThrow<TtlSleepSyncSettingsActivity>(renderer, mappedInput)) {
          startActivityForResult(std::move(sleep), [this](const ActivityResult&) {
            refreshValues();
            requestUpdate();
          });
        }
      } else if (row == 2) {
        startSync(TtlSyncActivity::kJobUpload);
      }
      return;
    case kGroupFirmware:
      if (row == 0) {
        startSync(TtlSyncActivity::kJobUpdate);
      } else if (row == 1) {
        if (auto rollback = makeUniqueNoThrow<TtlRollbackActivity>(renderer, mappedInput)) {
          startActivityForResult(std::move(rollback), [this](const ActivityResult&) { requestUpdate(); });
        }
      }
      return;
    case kGroupApps:
      if (row == 0) {
        if (auto settings = makeUniqueNoThrow<TtaAppsSettingsActivity>(renderer, mappedInput)) {
          startActivityForResult(std::move(settings), [this](const ActivityResult&) { requestUpdate(); });
        }
      } else if (row == 1) {
        startSync(TtlSyncActivity::kJobAppUpdate);
      } else if (row == 2) {
        if (auto widgets = makeUniqueNoThrow<TtlSettingsActivity>(renderer, mappedInput, true)) {
          startActivityForResult(std::move(widgets), [this](const ActivityResult&) { requestUpdate(); });
        }
      }
      return;
    case kGroupAccount:
      if (row == 0) {
        if (TTL_STORE.hasToken()) {
          confirmSignOut();
        } else {
          openPairing();
        }
      } else if (row == 1) {
        editServer();
      }
      return;
    default:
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

apps::HomeRect TtlHomeActivity::topSlotRect(const int slot) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int side = metrics.contentSidePadding;
  const int width = renderer.getScreenWidth();
  if (slot == 0) return apps::HomeRect{side, kCardTop, width - 2 * side, kCardHeight};
  const int bottom = contentBottom(renderer, mappedInput.hasTouch());
  const int rowsTop = kCardTop + kCardHeight + 16;
  const int gap = 14;
  const int rowH = std::max(64, (bottom - rowsTop - 3 * gap) / 4);
  const int index = slot - 1;
  return apps::HomeRect{side, rowsTop + index * (rowH + gap), width - 2 * side, rowH};
}

int TtlHomeActivity::subRowCount() const { return group_ < 0 ? 0 : groupRowCount(group_); }

apps::HomeRect TtlHomeActivity::subRowRect(const int row) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int side = metrics.contentSidePadding;
  const int width = renderer.getScreenWidth();
  const int bottom = contentBottom(renderer, mappedInput.hasTouch());
  // Same height and gap as the top-level group rows, stacked from just under the header.
  const int rowsTop = kCardTop + kCardHeight + 16;
  const int gap = 14;
  const int rowH = std::max(64, (bottom - rowsTop - 3 * gap) / 4);
  const int y0 = kCardTop;
  return apps::HomeRect{side, y0 + row * (rowH + gap), width - 2 * side, rowH};
}

void TtlHomeActivity::loop() {
  using Button = MappedInputManager::Button;
  if (mappedInput.wasReleased(Button::Back)) {
    if (group_ >= 0) {
      leaveGroup();
    } else {
      activityManager.goHome(HomeMenuItem::TTL);
    }
    return;
  }
  if (mappedInput.hasTouch()) {
    int tx = 0;
    int ty = 0;
    if (mappedInput.wasScreenTapped(tx, ty)) {
      const auto& metrics = UITheme::getInstance().getMetrics();
      if (ty < metrics.headerHeight + metrics.topPadding && tx < renderer.getScreenWidth() / 3) {
        if (group_ >= 0) {
          leaveGroup();
        } else {
          activityManager.goHome(HomeMenuItem::TTL);
        }
        return;
      }
      if (group_ >= 0) {
        for (int row = 0; row < subRowCount(); ++row) {
          if (subRowRect(row).contains(tx, ty)) {
            subFocus_ = row;
            haptic_feedback::touchAction();
            activateSub(row);
            return;
          }
        }
      } else {
        for (int slot = 0; slot < kTopSlots; ++slot) {
          if (topSlotRect(slot).contains(tx, ty)) {
            focus_ = slot;
            haptic_feedback::touchAction();
            activateTop(slot);
            return;
          }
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
    if (group_ >= 0) {
      subFocus_ = apps::homeStepFocus(subFocus_, subRowCount(), dir);
    } else {
      focus_ = apps::homeStepFocus(focus_, kTopSlots, dir);
    }
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(Button::Confirm)) {
    if (group_ >= 0) {
      activateSub(subFocus_);
    } else {
      activateTop(focus_);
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
  const int textX = x + 58;
  const int textW = x + w - 36 - textX;
  const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int block = titleH + 6 + lineH + 4 + lineH;
  int ty = y + (h - block) / 2;
  renderer.drawText(UI_12_FONT_ID, textX, ty,
                    renderer.truncatedText(UI_12_FONT_ID, line1.c_str(), textW, EpdFontFamily::BOLD).c_str(), true,
                    EpdFontFamily::BOLD);
  ty += titleH + 6;
  const std::string line2 =
      std::string(BoardConfig::isX4Pro() ? "X4 Pro" : "X4") + "  \xC2\xB7  Firmware v" + ttl::kVersionNumber;
  renderer.drawText(UI_10_FONT_ID, textX, ty, line2.c_str(), true);
  ty += lineH + 4;
  const std::string line3 = lastSyncText();
  renderer.drawText(UI_10_FONT_ID, textX, ty, line3.c_str(), true);
  const int dx = x + 12;
  const int dy = y + (h - 48) / 2;
  renderer.drawRoundedRect(dx, dy, 34, 48, 2, 4, true);
  renderer.drawLine(dx + 13, dy + 42, dx + 21, dy + 42, true);
  const int cx = x + w - 22;
  const int cy = y + 24;
  if (paired) {
    renderer.fillRoundedRect(cx - 7, cy - 7, 14, 14, 7, Color::Black);
  } else {
    renderer.drawRoundedRect(cx - 7, cy - 7, 14, 14, 2, 7, true);
  }
}

void TtlHomeActivity::drawRow(const int x, const int y, const int w, const int h, const uint8_t* icon,
                              const char* title, const char* subtitle, const char* value, const bool focused) const {
  if (focused) GUI.drawHomeStyleSelection(renderer, Rect{x, y, w, h});
  renderer.drawRoundedRect(x, y, w, h, 2, 10, true);
  const int iconY = y + (h - kIconSize) / 2;
  if (icon)
    apps::drawIconBits(renderer, x + kIconInset, iconY,
                       icon);  // 0.20.4: upright bits (drawIcon expects the rotated layout)
  const int textX = x + kTextInset;
  int labelW = x + w - 12 - textX;
  if (value) {
    const int vw = renderer.getTextWidth(UI_10_FONT_ID, value);
    renderer.drawText(UI_10_FONT_ID, x + w - 12 - vw, y + (h - renderer.getLineHeight(UI_10_FONT_ID)) / 2, value, true);
    labelW -= vw + 10;
  }
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int subH = renderer.getLineHeight(UI_10_FONT_ID);
  if (subtitle && subtitle[0]) {
    const int block = titleH + 4 + subH;
    const int ty = y + (h - block) / 2;
    renderer.drawText(UI_12_FONT_ID, textX, ty,
                      renderer.truncatedText(UI_12_FONT_ID, title, labelW, EpdFontFamily::BOLD).c_str(), true,
                      EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, textX, ty + titleH + 4,
                      renderer.truncatedText(UI_10_FONT_ID, subtitle, labelW).c_str(), true);
  } else {
    renderer.drawText(UI_12_FONT_ID, textX, y + (h - titleH) / 2,
                      renderer.truncatedText(UI_12_FONT_ID, title, labelW, EpdFontFamily::BOLD).c_str(), true,
                      EpdFontFamily::BOLD);
  }
}

const char* TtlHomeActivity::groupSubtitle(const int group, char* buf, const size_t size) {
  switch (group) {
    case kGroupSync: {
      char sleep[16];
      const char* state = apps::sleepsync::summary(sleepPrefs_, sleep, sizeof(sleep));
      std::snprintf(buf, size, "One Sync \xC2\xB7 Sync on sleep: %s", state);
      return buf;
    }
    case kGroupFirmware:
      std::snprintf(buf, size, "Check update \xC2\xB7 v%s \xC2\xB7 Rollback", ttl::kVersionNumber);
      return buf;
    case kGroupApps:
      return "Installed apps \xC2\xB7 Updates \xC2\xB7 Widgets";
    case kGroupAccount:
      accountValue_ = !TTL_STORE.hasToken()             ? "Pair with code"
                      : TTL_STORE.userDisplay().empty() ? "Signed in"
                                                        : TTL_STORE.userDisplay();
      serverValue_ = serverHost(TTL_STORE.serverUrl());
      std::snprintf(buf, size, "%s \xC2\xB7 %s", accountValue_.c_str(), serverValue_.c_str());
      return buf;
    default:
      return nullptr;
  }
}

const char* TtlHomeActivity::subValue(const int row, char* buf, const size_t size) {
  if (group_ == kGroupFirmware && row == 0) {
    if (ttl::ttlHasPendingUpdate('F')) return "New \xE2\x80\xA2";
    std::snprintf(buf, size, "v%s", ttl::kVersionNumber);
    return buf;
  }
  if (group_ == kGroupSync && row == 1) return apps::sleepsync::summary(sleepPrefs_, buf, size);
  if (group_ == kGroupAccount && row == 0) {
    accountValue_ = !TTL_STORE.hasToken()             ? "Pair with code"
                    : TTL_STORE.userDisplay().empty() ? "Signed in"
                                                      : TTL_STORE.userDisplay();
    return accountValue_.c_str();
  }
  if (group_ == kGroupAccount && row == 1) {
    serverValue_ = serverHost(TTL_STORE.serverUrl());
    return serverValue_.c_str();
  }
  return nullptr;
}

void TtlHomeActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const bool touch = mappedInput.hasTouch();
  renderer.clearScreen();
  const char* title = group_ < 0 ? "Teeny Tiny Library" : groupTitle(group_);
  if (!touch) {
    ttl::ui::drawStatusStrip(renderer);
    ttl::ui::drawHeader(renderer, title);
    const int x = ttl::ui::kSide;
    const int w = width - 2 * x;
    int y = ttl::ui::kHeaderBottom + 8;
    if (group_ < 0) {
      // Device status block (not a card): icon box, pairing, model, last sync.
      constexpr int blockH = 104;
      if (focus_ == 0) ttl::ui::ditherFill(renderer, x, y, w, blockH);
      const bool paired = TTL_STORE.hasToken();
      std::string line1 =
          !paired ? "Not paired" : (TTL_STORE.userDisplay().empty() ? "Paired" : "Paired: " + TTL_STORE.userDisplay());
      ttl::ui::drawIconBox(renderer, x + 10, y + (blockH - ttl::ui::kIconBox) / 2, apps::kTtlIcon);
      const int tx = x + 10 + ttl::ui::kIconBox + 14;
      int ty = y + 12;
      renderer.drawText(UI_12_FONT_ID, tx, ty, line1.c_str(), true, EpdFontFamily::BOLD);
      ty += renderer.getLineHeight(UI_12_FONT_ID) + 2;
      const std::string line2 = std::string("Xteink X4 Â· Firmware v") + ttl::kVersionNumber;
      renderer.drawText(UI_10_FONT_ID, tx, ty, line2.c_str(), true);
      ty += renderer.getLineHeight(UI_10_FONT_ID) + 2;
      const std::string line3 = lastSyncText();
      renderer.drawText(UI_10_FONT_ID, tx, ty, line3.c_str(), true);
      renderer.drawLine(x, y + blockH, x + w, y + blockH, true);
      y += blockH + 4;
      const uint8_t* icons[kGroupCount] = {apps::builtinIcon("Refresh"), apps::builtinIcon("Book"),
                                           apps::builtinIcon("Library"), apps::kTtlIcon};
      for (int group = 0; group < kGroupCount; ++group) {
        char buf[64];
        ttl::ui::Row row;
        row.icon = icons[group];
        row.title = groupTitle(group);
        row.subtitle = groupSubtitle(group, buf, sizeof(buf));
        row.chevron = true;
        row.selected = focus_ == group + 1;
        ttl::ui::drawRow(renderer, x, y, w, ttl::ui::kRowHeight, row);
        y += ttl::ui::kRowHeight;
      }
    } else {
      const uint8_t* syncIcons[] = {apps::builtinIcon("Refresh"), apps::builtinIcon("Wifi"),
                                    apps::builtinIcon("Folder")};
      const uint8_t* fwIcons[] = {apps::builtinIcon("Book"), apps::builtinIcon("Refresh")};
      const uint8_t* appIcons[] = {apps::builtinIcon("Folder"), apps::builtinIcon("Library"),
                                   apps::builtinIcon("Settings")};
      const uint8_t* acctIcons[] = {apps::kTtlIcon, apps::builtinIcon("Settings")};
      for (int row = 0; row < subRowCount(); ++row) {
        const uint8_t* icon = nullptr;
        if (group_ == kGroupSync)
          icon = syncIcons[row];
        else if (group_ == kGroupFirmware)
          icon = fwIcons[row];
        else if (group_ == kGroupApps)
          icon = appIcons[row];
        else
          icon = acctIcons[row];
        char buf[24];
        const char* label = subTitle(group_, row);
        if (group_ == kGroupAccount && row == 0 && TTL_STORE.hasToken()) label = "Account";
        ttl::ui::Row r;
        r.icon = icon;
        r.title = label;
        r.value = subValue(row, buf, sizeof(buf));
        r.chevron = r.value == nullptr;
        r.selected = subFocus_ == row;
        ttl::ui::drawRow(renderer, x, y, w, ttl::ui::kRowHeight, r);
        y += ttl::ui::kRowHeight;
      }
    }
    ttl::ui::drawHintBar(renderer, {tr(STR_BACK)}, {"Open"}, {tr(STR_DIR_UP)}, {tr(STR_DIR_DOWN)});
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }
  // Touch board: unchanged v0.20.6 layout until the Pro stage.
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, title, nullptr, true);

  if (group_ < 0) {
    const apps::HomeRect c = topSlotRect(0);
    if (focus_ == 0) GUI.drawHomeStyleSelection(renderer, Rect{c.x, c.y, c.w, c.h});
    drawStatusCard(c.x, c.y, c.w, c.h);
    const uint8_t* icons[kGroupCount] = {apps::builtinIcon("Wifi"), apps::builtinIcon("Book"),
                                         apps::builtinIcon("Folder"), apps::kTtlIcon};
    for (int group = 0; group < kGroupCount; ++group) {
      const apps::HomeRect r = topSlotRect(group + 1);
      char buf[64];
      drawRow(r.x, r.y, r.w, r.h, icons[group], groupTitle(group), groupSubtitle(group, buf, sizeof(buf)), nullptr,
              focus_ == group + 1);
    }
  } else {
    const uint8_t* syncIcons[] = {apps::builtinIcon("Wifi"), apps::builtinIcon("Wifi"), apps::builtinIcon("Folder")};
    const uint8_t* fwIcons[] = {apps::builtinIcon("Book"), apps::builtinIcon("Refresh")};
    const uint8_t* appIcons[] = {apps::builtinIcon("Folder"), apps::builtinIcon("Library"),
                                 apps::builtinIcon("Settings")};
    const uint8_t* acctIcons[] = {apps::kTtlIcon, apps::builtinIcon("Settings")};
    for (int row = 0; row < subRowCount(); ++row) {
      const uint8_t* icon = nullptr;
      if (group_ == kGroupSync)
        icon = syncIcons[row];
      else if (group_ == kGroupFirmware)
        icon = fwIcons[row];
      else if (group_ == kGroupApps)
        icon = appIcons[row];
      else
        icon = acctIcons[row];
      const apps::HomeRect r = subRowRect(row);
      char buf[24];
      const char* label = subTitle(group_, row);
      if (group_ == kGroupAccount && row == 0 && TTL_STORE.hasToken()) label = "Account";
      drawRow(r.x, r.y, r.w, r.h, icon, label, nullptr, subValue(row, buf, sizeof(buf)), subFocus_ == row);
    }
  }

  // cppcheck-suppress knownConditionTrueFalse
  if (!touch) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
