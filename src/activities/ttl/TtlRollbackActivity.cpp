#include "ttl/TtlRedesignUi.h"
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "HapticFeedback.h"
#include "MappedInputManager.h"
#include "TtlRollbackActivity.h"
#include "activities/ActivityManager.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "apps/HomeLayout.h"
#include "components/PageDots.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncStore.h"
#ifndef TTL_DISABLE_FIRMWARE_OTA
#include <Arduino.h>

#include "ttl/TtlOtaSession.h"
#endif

namespace {

constexpr const char* kSpoolPath = "/TTL/System/Out/rollback-latest.json";
constexpr size_t kMaxManifestBytes = 8192;
constexpr int kListTop = 172;
constexpr int kRowHeight = 84;
constexpr int kRowGap = 10;

apps::HomeRect rowRect(int screenWidth, int side, int index, int first = 0) {
  return apps::HomeRect{side, kListTop + (index - first) * (kRowHeight + kRowGap), screenWidth - 2 * side, kRowHeight};
}

// Rows that fit between the list top and the button hints (touch boards have no hints).
int rollbackVisibleRows(const GfxRenderer& renderer, bool touch) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int bottom = renderer.getScreenHeight() - (touch ? 8 : metrics.buttonHintsHeight) - 4;
  return std::max(1, (bottom - kListTop + kRowGap) / (kRowHeight + kRowGap));
}

// First visible row: pages of `visible` rows, the page holding the focus.
int rollbackFirst(int focus, int count, int visible) {
  if (count <= visible) return 0;
  const int page = std::clamp(focus, 0, count - 1) / visible;
  return std::min(page * visible, count - 1);
}

bool wifiConnected() { return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0); }

// Streams latest.json to SD, then reads it back once, so the TLS session and the JSON never share the heap.
bool fetchManifestToSd(std::string& body, std::string& error) {
  HalFile file;
  if (!Storage.openFileForWrite("TTL", kSpoolPath, file)) {
    error = "SD card error";
    return false;
  }
  size_t total = 0;
  bool overflow = false;
  int status = 0;
  HttpDownloader::FetchOptions options;
  options.accept = "application/json";
  options.statusOut = &status;
  const std::string url = ttl::ttlFirmwareLatestUrl(TTL_STORE.serverUrl());
  const bool ok = HttpDownloader::fetchUrl(
      url,
      [&](const uint8_t* data, size_t len) {
        if (total + len > kMaxManifestBytes) {
          overflow = true;
          return false;
        }
        if (file.write(data, len) != len) return false;
        total += len;
        return true;
      },
      options);
  file.close();
  if (!ok || overflow || status != 200) {
    Storage.remove(kSpoolPath);
    error = overflow ? "Bad update info" : "Network error";
    return false;
  }
  const bool read = Storage.readFileToString("TTL", kSpoolPath, kMaxManifestBytes, body);
  Storage.remove(kSpoolPath);
  if (!read) error = "SD card error";
  return read;
}

}  // namespace

void TtlRollbackActivity::onEnter() {
  Activity::onEnter();
  state_ = State::Loading;
  loadStarted_ = false;
  requestUpdate();
}

void TtlRollbackActivity::connectThenLoad() {
  if (wifiConnected()) {
    load();
    return;
  }
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    state_ = State::Error;
    message_ = "Low memory";
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(wifi), [this](const ActivityResult& result) {
    if (result.isCancelled || !wifiConnected()) {
      state_ = State::Error;
      message_ = "Wi-Fi needed";
      requestUpdate();
      return;
    }
    load();
  });
}

void TtlRollbackActivity::load() {
  {
    RenderLock lock(*this);
    state_ = State::Loading;
  }
  requestUpdateAndWait();
  std::string body;
  std::string error;
#ifdef SIMULATOR
  // Screenshot fixture only: a local versions list stands in for the network.
  const bool fixture =
      Storage.readFileToString("TTL", "/TTL/System/Out/rollback-fixture.json", kMaxManifestBytes, body);
#else
  const bool fixture = false;
#endif
  if (!fixture && !fetchManifestToSd(body, error)) {
    state_ = State::Error;
    message_ = error;
    requestUpdate();
    return;
  }
  versions_.clear();
  if (!ttl::ttlParseRollbackVersions(body, ttl::kVersionNumber, versions_, error)) {
    state_ = State::Error;
    message_ = error.empty() ? "Bad update info" : error;
  } else {
    state_ = versions_.empty() ? State::Empty : State::List;
  }
  focus_ = 0;
  requestUpdate();
}

void TtlRollbackActivity::confirmInstall(const int index) {
  if (index < 0 || index >= static_cast<int>(versions_.size())) return;
  const std::string version = versions_[static_cast<size_t>(index)].version;
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, "Rollback Firmware",
                                                         "Download & install v" + version + "?");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this, index](const ActivityResult& result) {
    if (result.isCancelled) {
      requestUpdate();
      return;
    }
    install(index);
  });
}

void TtlRollbackActivity::install(const int index) {
  if (index < 0 || index >= static_cast<int>(versions_.size())) return;
#ifndef TTL_DISABLE_FIRMWARE_OTA
  const auto& v = versions_[static_cast<size_t>(index)];
  ttl::TtlFirmwareManifest manifest;
  manifest.version = v.version;
  manifest.downloadUrl = v.url;
  manifest.sha256 = v.sha256;
  manifest.size = v.size;
  {
    RenderLock lock(*this);
    state_ = State::Installing;
    installIndex_ = index;
    progress_ = 0;
  }
  requestUpdateAndWait();
  TtlOtaCallbacks callbacks;
  callbacks.ctx = this;
  callbacks.onProgress = [](int percent, void* ctx) {
    auto* self = static_cast<TtlRollbackActivity*>(ctx);
    if (percent / 5 == self->progress_ / 5 && percent != 100) return;
    self->progress_ = percent;
    self->requestUpdate();
  };
  const TtlOtaInstallResult result = ttlInstallFirmwareUpdate(manifest, callbacks);
  if (result.kind == TtlOtaInstallKind::Ok) {
    ESP.restart();
    return;
  }
  state_ = State::Failed;
  message_ = result.message.empty() ? "Install failed" : result.message;
  requestUpdate();
#else
  state_ = State::Failed;
  message_ = "Not available in the simulator";
  requestUpdate();
#endif
}

void TtlRollbackActivity::loop() {
  using Button = MappedInputManager::Button;
  if (state_ == State::Loading && !loadStarted_) {
    loadStarted_ = true;
    connectThenLoad();
    return;
  }
  if (state_ == State::Installing) return;
  if (mappedInput.wasReleased(Button::Back)) {
    finish();
    return;
  }
  if (state_ == State::Error || state_ == State::Failed) {
    if (mappedInput.wasReleased(Button::Confirm)) {
      if (state_ == State::Failed && installIndex_ >= 0) {
        confirmInstall(installIndex_);
      } else {
        connectThenLoad();
      }
    }
    return;
  }
  if (state_ != State::List) return;
  const int count = static_cast<int>(versions_.size());
  if (mappedInput.hasTouch()) {
    int tx = 0;
    int ty = 0;
    if (mappedInput.wasScreenTapped(tx, ty)) {
      const auto& metrics = UITheme::getInstance().getMetrics();
      if (ty < metrics.headerHeight + metrics.topPadding && tx < renderer.getScreenWidth() / 3) {
        finish();
        return;
      }
      const int visible = rollbackVisibleRows(renderer, true);
      const int first = rollbackFirst(focus_, count, visible);
      for (int i = first; i < count && i < first + visible; ++i) {
        if (rowRect(renderer.getScreenWidth(), metrics.contentSidePadding, i, first).contains(tx, ty)) {
          focus_ = i;
          haptic_feedback::touchAction();
          confirmInstall(i);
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
    focus_ = apps::homeStepFocus(focus_, count, dir);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(Button::Confirm)) confirmInstall(focus_);
}

void TtlRollbackActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int side = metrics.contentSidePadding;
  renderer.clearScreen();
  if (mappedInput.hasTouch()) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, "Rollback Firmware", nullptr,
                   true);
  } else {
    ttl::ui::drawStatusStrip(renderer);
    ttl::ui::drawHeader(renderer, "Rollback firmware");
  }
  const std::string current = std::string("Current: v") + ttl::kVersionNumber;
  renderer.drawText(UI_10_FONT_ID, side + 4, 112, current.c_str(), true);
  renderer.drawText(UI_10_FONT_ID, side + 4, 140, "Pick a version to install", true);

  const char* hintConfirm = tr(STR_SELECT);
  switch (state_) {
    case State::Loading:
      renderer.drawCenteredText(UI_12_FONT_ID, 360, "Loading versions...", true, EpdFontFamily::BOLD);
      hintConfirm = "";
      break;
    case State::Empty:
      renderer.drawCenteredText(UI_12_FONT_ID, 340, "No earlier versions listed", true, EpdFontFamily::BOLD);
      hintConfirm = "";
      break;
    case State::Error:
    case State::Failed:
      renderer.drawCenteredText(UI_12_FONT_ID, 340, message_.c_str(), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, 380, "Press Select to try again", true);
      hintConfirm = tr(STR_RETRY);
      break;
    case State::Installing: {
      char line[48];
      const std::string v = installIndex_ >= 0 ? versions_[static_cast<size_t>(installIndex_)].version : std::string();
      std::snprintf(line, sizeof(line), "Installing v%s  %d%%", v.c_str(), progress_);
      renderer.drawCenteredText(UI_12_FONT_ID, 340, line, true, EpdFontFamily::BOLD);
      const int barW = width - 2 * side - 40;
      renderer.drawRoundedRect(side + 20, 390, barW, 14, 1, 7, true);
      const int fill = (barW - 4) * std::clamp(progress_, 0, 100) / 100;
      if (fill > 0) renderer.fillRoundedRect(side + 22, 392, std::max(fill, 8), 10, 5, Color::Black);
      hintConfirm = "";
      break;
    }
    case State::List:
      const int total = static_cast<int>(versions_.size());
      const int visible = rollbackVisibleRows(renderer, mappedInput.hasTouch());
      const int first = rollbackFirst(focus_, total, visible);
      if (total > visible) {
        const int pages = pageCountFor(total, visible);
        const int listBottom = renderer.getScreenHeight() - (mappedInput.hasTouch() ? 8 : metrics.buttonHintsHeight);
        drawPageDots(renderer, 9, (kListTop + listBottom) / 2, listBottom - kListTop - 8, pages, first / visible);
      }
      for (int i = first; i < total && i < first + visible; ++i) {
        const auto& v = versions_[static_cast<size_t>(i)];
        const apps::HomeRect r = rowRect(width, side, i, first);
        if (!mappedInput.hasTouch()) {
          ttl::ui::Row row;
          const std::string title = "v" + v.version + (v.version == "0.2.0" ? "  (safe fallback)" : "");
          std::string sub = v.label;
          if (!v.date.empty()) sub += (sub.empty() ? "" : "  ") + v.date;
          const std::string size = v.size > 0 ? ttl::ttlFormatFirmwareSize(v.size) : std::string();
          row.title = title.c_str();
          row.subtitle = sub.empty() ? nullptr : sub.c_str();
          row.value = size.empty() ? nullptr : size.c_str();
          row.selected = static_cast<int>(i) == focus_;
          ttl::ui::drawRow(renderer, r.x, r.y, r.w, r.h, row);
          continue;
        }
        renderer.drawRoundedRect(r.x, r.y, r.w, r.h, 2, 12, true);
        const std::string title = "v" + v.version;
        renderer.drawText(UI_12_FONT_ID, r.x + 18, r.y + 12, title.c_str(), true, EpdFontFamily::BOLD);
        std::string sub = v.label;
        if (!v.date.empty()) sub += (sub.empty() ? "" : "  ") + v.date;
        if (!sub.empty()) renderer.drawText(UI_10_FONT_ID, r.x + 18, r.y + 46, sub.c_str(), true);
        if (v.size > 0) {
          const std::string size = ttl::ttlFormatFirmwareSize(v.size);
          const int sw = renderer.getTextWidth(UI_10_FONT_ID, size.c_str());
          renderer.drawText(UI_10_FONT_ID, r.x + r.w - 18 - sw, r.y + (r.h - renderer.getLineHeight(UI_10_FONT_ID)) / 2,
                            size.c_str(), true);
        }
      }
      break;
  }
  if (!mappedInput.hasTouch()) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), hintConfirm, tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
