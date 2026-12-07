// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "TtlNewsActivity.h"

#include <Arduino.h>
#include <Bitmap.h>
#include <FontCacheManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <iterator>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/NewsListView.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"
#include "util/TaskWatchdog.h"

namespace {

constexpr unsigned long kSourceHoldMs = 500;

}  // namespace

TtlNewsActivity::TtlNewsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ttl::TtlNewsResume resume)
    : Activity("TtlNews", renderer, mappedInput), resume_(std::move(resume)), list_(renderer) {}

void TtlNewsActivity::onEnter() {
  loadIndex();
  {
    RenderLock lock(*this);
    list_.applyScriptFont();
  }
  list_.applyResume(resume_);
  Activity::onEnter();
  requestUpdate();
  const bool retry = ttl::ttlConsumeNewsRetry();
  // A refresh the user started gets a fresh set of automatic low-memory resumes.
  if (resume_.startRefresh && !retry) ttl::ttlResetNewsRetry();
  if (resume_.startRefresh || retry) startRefresh();
}

void TtlNewsActivity::onExit() {
  Activity::onExit();
  if (wifiUsed_ && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    if (openReaderOnExit_) {
      silentRestartToReader();
    } else {
      silentRestartToNews();
    }
  }
}

void TtlNewsActivity::onBackButton() { onGoHome(); }

TtlNewsActivity::Layout TtlNewsActivity::currentLayout() const {
  if (!TTL_STORE.hasToken()) return Layout::Unpaired;
  if (list_.empty()) return Layout::Empty;
  return Layout::Ready;
}

void TtlNewsActivity::loadIndex(const bool sweepRetention) {
  ttl::ttlMigrateLegacySystemFiles();
  // Drop articles older than "Keep news on device" (no-op without a valid clock). A refresh
  // already swept, so it reloads without a second pass over the index.
  if (sweepRetention) ttl::ttlSweepNewsRetention(SETTINGS.ttlNewsKeepDays, false);
  std::vector<std::string> read;
  ttl::ttlLoadNewsRead(read);
  list_.load(ttl::kNewsIndexPath, read);
  ttl::ttlSaveNewsRead(list_.readList());
}

void TtlNewsActivity::navigate(void (NewsListView::*move)(int), const int direction) {
  if (currentLayout() != Layout::Ready) return;
  RenderLock lock(*this);
  (list_.*move)(direction);
}

void TtlNewsActivity::confirm() {
  if (currentLayout() != Layout::Ready) return;
  openFocusedArticle();
}

void TtlNewsActivity::loop() {
  if (busy_) {
    mappedInput.update(true);
    if (mappedInput.isPressed(MappedInputManager::Button::Back) ||
        mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      cancelRequested_ = true;
    }
    if (mappedInput.wasHomeGesture()) {
      cancelRequested_ = true;
      goHomeRequested_ = true;
    }
    return;
  }

  if (mappedInput.wasHomeGesture()) {
    onGoHome();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onBackButton();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    confirm();
    return;
  }
  // Long-press Left/Right turns this source's pages, then switches source
  // (circular). wasLongPressed() swallows the release that follows, so a long
  // press never also fires the short-press article step below.
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Left, kSourceHoldMs)) {
    navigate(&NewsListView::longStep, -1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Right, kSourceHoldMs)) {
    navigate(&NewsListView::longStep, 1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    navigate(&NewsListView::step, -1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    navigate(&NewsListView::step, 1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Up, 500)) {
    navigate(&NewsListView::hopSection, -1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Down, 500)) {
    navigate(&NewsListView::hopSection, 1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    navigate(&NewsListView::step, -1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    navigate(&NewsListView::step, 1);
    requestUpdate();
    return;
  }
}

void TtlNewsActivity::openFocusedArticle() {
  const auto* entry = list_.focusedEntry();
  if (!entry) return;
  const std::string path = std::string(ttl::kNewsDirectory) + "/" + entry->filename;
  if (!Storage.exists(path.c_str())) {
    statusTitle_ = "File missing";
    requestUpdate();
    return;
  }
  ttl::ttlSaveNewsResume(list_.cursor());
  if (wifiUsed_) {
    APP_STATE.openEpubPath = path;
    APP_STATE.saveToFile();
    openReaderOnExit_ = true;
  }
  activityManager.goToReader(path);
}

bool TtlNewsActivity::wifiConnected() const {
  return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

void TtlNewsActivity::startRefresh() {
  if (!TTL_STORE.hasToken()) return;
  wifiUsed_ = true;
  if (wifiConnected()) {
    runRefresh();
    return;
  }
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    statusTitle_ = "Low memory";
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(wifi), [this](const ActivityResult& result) {
    if (result.isCancelled || !wifiConnected()) {
      statusTitle_ = "Wi-Fi needed";
      requestUpdate();
      return;
    }
    runRefresh();
  });
}

void TtlNewsActivity::releaseListMemory() {
  // The download screen needs none of the list; loadIndex() rebuilds it after the run.
  list_.release();
}

void TtlNewsActivity::runRefresh() {
  {
    RenderLock lock(*this);
    releaseListMemory();
    busy_ = true;
    cancelRequested_ = false;
    goHomeRequested_ = false;
    statusTitle_ = "Fetching news";
    statusSource_.clear();
    statusLang_.clear();
    statusLogoId_.clear();
    statusIndex_ = 0;
    statusTotal_ = 0;
  }
  requestUpdateAndWait();

  TtlSyncCallbacks callbacks;
  callbacks.ctx = this;
  callbacks.cancel = &cancelRequested_;
  callbacks.onStatus = [](const TtlSyncStatus& status, void* ctx) {
    auto* self = static_cast<TtlNewsActivity*>(ctx);
    {
      RenderLock lock(*self);
      self->statusTitle_ = status.title.empty() ? "Fetching news" : status.title;
      self->statusSource_ = status.source;
      self->statusLang_ = status.lang;
      self->statusLogoId_ = status.logoId;
      self->statusIndex_ = status.index;
      self->statusTotal_ = status.total;
    }
    self->requestUpdateAndWait();
  };
  callbacks.releaseMemory = [](void* ctx) {
    auto* self = static_cast<TtlNewsActivity*>(ctx);
    RenderLock lock(*self);
    self->releaseListMemory();
    if (auto* fcm = self->renderer.getFontCacheManager()) fcm->releaseSdFontCaches();
  };
  callbacks.pump = [](void* ctx) {
    auto* self = static_cast<TtlNewsActivity*>(ctx);
    self->mappedInput.update(true);
    if (self->mappedInput.isPressed(MappedInputManager::Button::Back) ||
        self->mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      self->cancelRequested_ = true;
    }
    if (self->mappedInput.wasHomeGesture()) {
      self->cancelRequested_ = true;
      self->goHomeRequested_ = true;
    }
  };

  std::string message;
  bool cancelled = false;
  {
    // Keep only the summary: the per-article result list (up to ~80 titles) must be freed
    // before the index is reloaded, or the two together can exhaust the heap (v0.4.8 crash).
    TtlSyncRunResult result = ttlRunNewsSync(callbacks);
    message = std::move(result.message);
    cancelled = result.cancelled;
  }
  busy_ = false;
  statusSource_.clear();
  statusLang_.clear();
  statusLogoId_.clear();
  // The pump callback sets goHomeRequested_ on the home gesture.
  // cppcheck-suppress knownConditionTrueFalse
  if (goHomeRequested_) {
    onGoHome(HomeMenuItem::NEWS);
    return;
  }
  loadIndex(/*sweepRetention=*/false);  // the sync already ran retention
  list_.applyResume(resume_);
  statusTitle_ = cancelled ? "Stopped" : message;
  requestUpdate();
  if (wifiUsed_) silentRestartToNews();
}

void TtlNewsActivity::drawHeaderBar(const int width, const int barY, const int barH) {
  // While articles download, the "x / y" counter sits in the top bar beside the page title.
  char count[24] = "";
  if (busy_ && !statusSource_.empty() && statusTotal_ > 0) {
    std::snprintf(count, sizeof(count), "%d / %d", statusIndex_, statusTotal_);
  }
  GUI.drawHeader(renderer, Rect{0, barY, width, barH}, "Newspaper", count[0] ? count : nullptr);
}

int TtlNewsActivity::drawSourceLogo(const std::string& logoId, const int x, const int y, const int size) const {
  if (!ttl::ttlIsSafeNewsLogoId(logoId)) return 0;
  const std::string path = ttl::ttlNewsLogoPath(logoId);
  if (!Storage.exists(path.c_str())) return 0;
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return 0;
  int drawn = 0;
  {
    Bitmap bitmap(file);
    if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() <= ttl::kNewsLogoSize * 2 &&
        bitmap.getHeight() <= ttl::kNewsLogoSize * 2 && renderer.drawBitmap(bitmap, x, y, size, size)) {
      drawn = size;
    }
  }
  file.close();
  return drawn;
}

void TtlNewsActivity::drawDownloadHeadline(const int x, const int y, const int width, const int height) {
  const int margin = 20;
  const int textW = std::max(1, width - margin * 2);
  int cy = y + 16;

  // Source on top ("BBC Tamil", "Ars Technica"), led by its logo when one is on the card.
  const int sourceFont = UI_12_FONT_ID;
  const int sourceH = renderer.getLineHeight(sourceFont);
  const int logoSize = ttl::kNewsLogoSize;
  const int rowH = std::max(sourceH, logoSize);
  const int logoW = drawSourceLogo(statusLogoId_, x + margin, cy + (rowH - logoSize) / 2, logoSize);
  const int nameX = x + margin + (logoW > 0 ? logoW + 10 : 0);
  const auto sourceLines = renderer.wrappedText(sourceFont, statusSource_.c_str(),
                                                std::max(1, x + width - margin - nameX), 1, EpdFontFamily::BOLD);
  if (!sourceLines.empty()) {
    renderer.drawText(sourceFont, nameX, cy + (rowH - sourceH) / 2, sourceLines.front().c_str(), true,
                      EpdFontFamily::BOLD);
  }
  cy += rowH + 8;

  // Headline, centred both ways in the space left. Short titles get a bigger face, long ones step
  // down, never below the old UI_12. Tamil only has its SD fallback at the UI sizes, so it stays
  // on UI_12 (no boxes).
  const int bottom = y + height - 8;
  const int areaH = std::max(1, bottom - cy);
  const bool tamil = ttl::ttlNeedsTamilFont(statusLang_, statusTitle_);
  static constexpr int kHeadlineFonts[] = {NOTOSANS_18_FONT_ID, NOTOSANS_16_FONT_ID, NOTOSANS_14_FONT_ID,
                                           UI_12_FONT_ID};
  const int last = static_cast<int>(std::size(kHeadlineFonts)) - 1;
  int tier = tamil ? last : ttl::ttlHeadlineTier(statusTitle_);
  const auto style = tamil ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD;
  for (;; ++tier) {
    const int font = kHeadlineFonts[tier];
    const int lineH = renderer.getLineHeight(font);
    const int maxLines = std::max(1, areaH / std::max(1, lineH));
    const auto lines =
        renderer.wrappedText(font, statusTitle_.c_str(), textW, tier == last ? maxLines : maxLines + 1, style);
    if (tier<last&& static_cast<int>(lines.size())> maxLines) continue;  // would overflow: step down
    const int blockH = static_cast<int>(lines.size()) * lineH;
    int ly = cy + std::max(0, (areaH - blockH) / 2);
    for (const auto& line : lines) {
      const int lineW = std::min(textW, renderer.getTextWidth(font, line.c_str(), style));
      renderer.drawText(font, x + margin + (textW - lineW) / 2, ly, line.c_str(), true, style);
      ly += lineH;
    }
    break;
  }
}

void TtlNewsActivity::drawFooter() {
  const char* confirmed = currentLayout() == Layout::Ready ? "Open" : "";
  const auto labels = mappedInput.mapLabels("Back", confirmed, currentLayout() == Layout::Ready ? "Up" : "",
                                            currentLayout() == Layout::Ready ? "Down" : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void TtlNewsActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const int barY = metrics.topPadding;
  const int barH = metrics.headerHeight;
  const int footerH = metrics.buttonHintsHeight;
  const int contentY = barY + barH;
  const int contentH = std::max(1, height - contentY - footerH);

  drawHeaderBar(width, barY, barH);

  if (busy_ && !statusSource_.empty()) {
    drawDownloadHeadline(0, contentY, width, contentH);
  } else if (busy_) {
    const char* message = statusTitle_.empty() ? "Fetching news" : statusTitle_.c_str();
    NewsListView::drawCenteredMessage(renderer, 0, contentY, width, contentH, message);
  } else if (currentLayout() == Layout::Unpaired) {
    NewsListView::drawCenteredMessage(renderer, 0, contentY, width, contentH, "Pair in TTL Sync to get news");
  } else if (currentLayout() == Layout::Empty) {
    NewsListView::drawCenteredMessage(renderer, 0, contentY, width, contentH, "No news yet — use Deliver Now on Home");
  } else {
    list_.draw(0, contentY, width, contentH);
  }

  drawFooter();
  renderer.displayBuffer();
}
