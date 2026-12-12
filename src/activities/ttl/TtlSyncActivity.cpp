// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "TtlSyncActivity.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include <variant>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/ttl/UpdateAlertActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "apps/AppIcon.h"
#include "components/BigText.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"
#include "tta/TtaAppHook.h"
#include "tta/TtaFetchPlan.h"
#include "tta/TtaRegistry.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"
#include "util/TaskWatchdog.h"

namespace fui = freeink::ui;

namespace {
constexpr const char* kPairInstruction = "Go to teenytinylibrary.app/pair";
}  // namespace

TtlSyncActivity::TtlSyncActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string fetchApp,
                                 const bool fetchResume, const uint8_t autoStart)
    : UiListActivity("TtlSync", renderer, mappedInput),
      fetchApp_(std::move(fetchApp)),
      fetchResume_(fetchResume),
      autoStart_(autoStart) {
  for (int i = 0; i < kMaxRows; ++i) rowItems_[i].actionValue = static_cast<int16_t>(i);
}

void TtlSyncActivity::onEnter() {
  maybeFetchDisplay();
  UiListActivity::onEnter();
  if (fetchApp_.empty()) {
    const uint8_t start = std::exchange(autoStart_, 0);
    if (start == 1) startSync();
    if (start == 2) startUpdateCheck();
    return;
  }
  // Deliver Now: a run the user started gets a fresh set of automatic low-memory resumes.
  if (!fetchResume_) ttl::ttlResetFetchRetry();
#if TTA_ENABLED
  // Stage 0, before Wi-Fi: the app writes its first queue and names the script its cards need.
  tta::Manifest manifest;
  fetchTitle_ = tta::readManifest(fetchApp_, manifest) ? manifest.name : fetchApp_;
  fetchHeading_ = fetchTitle_ + " list";
  fetchIcon_ = apps::appIcon(fetchApp_.c_str(), manifest.icon.c_str(), fetchIconBits_);
  int32_t next = 0;
  std::string error;
  const int32_t args[2] = {0, tta::kFetchComplete};
  if (!tta::runAppHook(fetchApp_, "tta_on_fetch", args, 2, next, error)) {
    ttlAppendSyncLog("fetch " + fetchApp_ + ": " + error);
    showResult(false, false, "Update " + fetchTitle_);
    return;
  }
  if ((next & tta::kFetchRun) == 0) {
    showResult(true, false, "Nothing to fetch");
    return;
  }
  applyScript(tta::fetchScript(next));  // before Wi-Fi/TLS: Tamil text on the cards
#endif
  if (!TTL_STORE.hasToken()) {
    showResult(false, false, "Pair with code");
    return;
  }
  connectThen(NetJob::Fetch);
}

int TtlSyncActivity::listCount() const {
  if (screen_ == Screen::Items) return static_cast<int>(itemRows_.size());
  return kRows;  // signed in and out both list five rows
}

TtlSyncActivity::Row TtlSyncActivity::rowAt(const int index) const {
  static constexpr Row kLoggedOut[] = {Row::Pair, Row::Sync, Row::Server, Row::SignOut, Row::Update};
  static constexpr Row kLoggedIn[] = {Row::Sync, Row::Upload, Row::Server, Row::SignOut, Row::Update};
  if (TTL_STORE.hasToken()) {
    if (index < 0 || index >= kRows) return Row::Sync;
    return kLoggedIn[index];
  }
  if (index < 0 || index >= kRows) return Row::Pair;
  return kLoggedOut[index];
}

const char* TtlSyncActivity::rowLabel(const Row row) {
  switch (row) {
    case Row::Pair:
      return "Pair with code";
    case Row::Sync:
      return "One Sync";
    case Row::Upload:
      return "Upload system files";
    case Row::Server:
      return "Server";
    case Row::SignOut:
      return "Sign out";
    case Row::Update:
      return "Check for Update";
  }
  return "";
}

std::string TtlSyncActivity::rowValue(const Row row) const {
  switch (row) {
    case Row::Sync:
      if (!TTL_STORE.hasToken()) return "Pair with code";
      if (!TTL_STORE.userDisplay().empty()) return TTL_STORE.userDisplay();
      return "Signed in";
    case Row::Server:
      return TTL_STORE.serverUrl();
    case Row::Upload:
      return "";
    case Row::Update:
      return ttl::ttlHasPendingUpdate('F') ? "New \xE2\x80\xA2" : "";  // RAM-cached: no SD read per paint
    case Row::Pair:
    case Row::SignOut:
      return "";
  }
  return "";
}

bool TtlSyncActivity::tlsHeapOk() const {
  return ESP.getFreeHeap() >= HttpDownloader::MIN_TLS_FREE_HEAP &&
         ESP.getMaxAllocHeap() >= HttpDownloader::MIN_TLS_MAX_ALLOC;
}

void TtlSyncActivity::onExit() {
  Activity::onExit();
  if (wifiUsed_ && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    // Opening a book from the result list reboots straight into the reader on a clean heap.
    if (openReaderOnExit_) {
      silentRestartToReader();
    } else {
      silentRestart();
    }
  }
}

bool TtlSyncActivity::wifiConnected() const {
  return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

void TtlSyncActivity::showResult(const bool ok, const bool cancelled, const std::string& message) {
  {
    RenderLock lock(*this);
    screen_ = Screen::Result;
    resultOk_ = ok;
    resultCancelled_ = cancelled;
    resultHeading_.clear();
    resultMessage_ = message;
    pending_ = {};
  }
  requestUpdate();
}

void TtlSyncActivity::showNotice(const char* heading, const std::string& message) {
  {
    RenderLock lock(*this);
    screen_ = Screen::Result;
    resultOk_ = false;
    resultCancelled_ = false;
    resultHeading_ = heading == nullptr ? "" : heading;
    resultMessage_ = message;
    pending_ = {};
  }
  requestUpdate();
}

void TtlSyncActivity::showItems(const char* heading, std::vector<TtlSyncItem> items) {
  {
    RenderLock lock(*this);
    screen_ = Screen::Items;
    itemsHeading_ = heading == nullptr ? "" : heading;
    items_ = std::move(items);
    itemRows_.assign(items_.size(), freeink::ui::ListItem{});
    for (size_t i = 0; i < items_.size(); ++i) {
      itemRows_[i].label = items_[i].title.c_str();
      itemRows_[i].subtitle = items_[i].subtitle.empty() ? nullptr : items_[i].subtitle.c_str();
      itemRows_[i].actionValue = static_cast<int16_t>(i);
    }
  }
  moveSelectionTo(0);
}

void TtlSyncActivity::openItem(const int index) {
  if (index < 0 || index >= static_cast<int>(items_.size())) return;
  const std::string path = items_[static_cast<size_t>(index)].path;
  if (!Storage.exists(path.c_str())) {
    showResult(false, false, "File missing");
    return;
  }
  APP_STATE.openEpubPath = path;
  APP_STATE.saveToFile();
  openReaderOnExit_ = true;
  activityManager.goToReader(path);
}

void TtlSyncActivity::backToMenu() {
  maybeFetchDisplay();
  {
    RenderLock lock(*this);
    if (screen_ == Screen::Items) {
      items_.clear();
      itemRows_.clear();
    }
    screen_ = Screen::Menu;
    pending_ = {};
    offerVersion_.clear();
    offerSize_.clear();
    offerNotes_.clear();
    resultHeading_.clear();
    pairNotice_.clear();
    clearPairSecrets();
  }
  requestUpdate();
}

bool TtlSyncActivity::handleCustomInput() {
  switch (screen_) {
    case Screen::Menu:
      return false;
    case Screen::Items:
      if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
        backToMenu();
        moveSelectionTo(0);
        return true;
      }
      return false;
    case Screen::Pair:
      if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
        backToMenu();
        return true;
      }
      if (static_cast<int32_t>(static_cast<uint32_t>(millis()) - pairDeadlineMs_) >= 0) {
        showPairExpired("Code expired");
        return true;
      }
      if (static_cast<int32_t>(static_cast<uint32_t>(millis()) - nextPollMs_) >= 0) pollPair();
      return true;
    case Screen::PairExpired:
      if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
        startPair();
        return true;
      }
      if (mappedInput.wasReleased(MappedInputManager::Button::Back)) backToMenu();
      return true;
    case Screen::Busy:
      if (mappedInput.wasPressed(MappedInputManager::Button::Back) ||
          mappedInput.isPressed(MappedInputManager::Button::Back)) {
        cancelRequested_ = true;
      }
      return true;
    case Screen::Offer:
      if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
        startInstall();
        return true;
      }
      if (mappedInput.wasReleased(MappedInputManager::Button::Back)) backToMenu();
      return true;
    case Screen::Result:
      if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
          mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
        backToMenu();
      }
      return true;
  }
  return true;
}

void TtlSyncActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  if (screen_ == Screen::Items) {
    fui::ListProps itemProps;
    itemProps.items = itemRows_.data();
    itemProps.count = static_cast<uint16_t>(itemRows_.size());
    itemProps.action = ACTION_ROW;
    itemProps.inputMask = fui::InputTouch;
    syncListViewport(screen, itemProps);
    screen.list(itemProps);
    return;
  }

  const int count = listCount();
  for (int i = 0; i < count; ++i) {
    const Row row = rowAt(i);
    rowItems_[i].label = rowLabel(row);
    rowItems_[i].actionValue = static_cast<int16_t>(i);
    rowValues_[i] = rowValue(row);
    rowItems_[i].value = rowValues_[i].empty() ? nullptr : rowValues_[i].c_str();
  }

  fui::ListProps props;
  props.items = rowItems_;
  props.count = static_cast<uint16_t>(count);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void TtlSyncActivity::editServer() {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, "Server", TTL_STORE.serverUrl(),
                                                           ttl::kMaxServerUrl, InputType::Url);
  if (!keyboard) {
    LOG_ERR("TTL", "OOM: keyboard");
    showResult(false, false, "Low memory");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled || !std::holds_alternative<KeyboardResult>(result.data)) return;
    const auto& text = std::get<KeyboardResult>(result.data).text;
    std::string url;
    std::string error;
    if (!ttl::ttlNormalizeServerUrl(text, url, error)) {
      showResult(false, false, error.empty() ? "Bad URL" : error);
      return;
    }
    if (url == ttl::kDefaultServerUrl) url.clear();
    TTL_STORE.setServerUrl(url);
    if (!TTL_STORE.saveToFile()) {
      showResult(false, false, "SD error");
      return;
    }
    requestUpdate();
  });
}

void TtlSyncActivity::activateIndex(const int index) {
  if (screen_ == Screen::Items) {
    app.clearTapFlash();
    openItem(index);
    return;
  }
  if (screen_ != Screen::Menu || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  switch (rowAt(index)) {
    case Row::Pair:
      startPair();
      return;
    case Row::Sync:
      startSync();
      return;
    case Row::Upload:
      startUploadSystemFiles();
      return;
    case Row::Server:
      editServer();
      return;
    case Row::SignOut:
      TTL_STORE.clearSecrets();
      displayFetchAttempted_ = false;
      if (!TTL_STORE.saveToFile()) showResult(false, false, "SD error");
      requestUpdate();
      return;
    case Row::Update:
      showFirmwareAlert();
      return;
  }
}

void TtlSyncActivity::applyScript(const int32_t script) {
#if TTA_ENABLED
  if (script != tta::kFetchScriptTamil) return;
  RenderLock lock(*this);
  ttl::ttlApplyScriptFont(renderer, "ta", "");
#else
  (void)script;
#endif
}

void TtlSyncActivity::showFirmwareAlert() {
  const std::vector<ttl::TtlUpdate> updates = ttl::ttlPendingUpdates();
  const ttl::TtlUpdate* firmware = ttl::ttlFindUpdate(updates, 'F');
  auto alert =
      firmware ? makeUniqueNoThrow<UpdateAlertActivity>(renderer, mappedInput, *firmware, "Firmware") : nullptr;
  if (!alert) {
    startUpdateCheck();
    return;
  }
  startActivityForResult(std::move(alert), [this](const ActivityResult& result) {
    if (!result.isCancelled) {
      startUpdateCheck();
      return;
    }
    requestUpdate();
  });
}

void TtlSyncActivity::connectThen(const NetJob job) {
  wifiUsed_ = true;
  if (wifiConnected()) {
    runNetJob(job);
    return;
  }
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    LOG_ERR("TTL", "OOM: Wi-Fi selection");
    showResult(false, false, "Low memory");
    return;
  }
  startActivityForResult(std::move(wifi), [this, job](const ActivityResult& result) {
    if (result.isCancelled || !wifiConnected()) {
      showResult(false, false, "Wi-Fi needed");
      return;
    }
    runNetJob(job);
  });
}

void TtlSyncActivity::runNetJob(const NetJob job) {
  switch (job) {
    case NetJob::Sync:
      runSync(false);
      return;
    case NetJob::Fetch:
      runSync(true);
      return;
    case NetJob::Update:
      checkForUpdate();
      return;
    case NetJob::Pair:
      beginPair();
      return;
    case NetJob::Upload:
      runUploadSystemFiles();
      return;
  }
}

void TtlSyncActivity::clearPairSecrets() {
  pairCode_.clear();
  pollToken_.clear();
  pairHint_.clear();
}

void TtlSyncActivity::showPairExpired(const char* message) {
  {
    RenderLock lock(*this);
    screen_ = Screen::PairExpired;
    pairNotice_ = message == nullptr ? "Code expired" : message;
    clearPairSecrets();
  }
  requestUpdate();
}

void TtlSyncActivity::finishPair(const ttl::TtlPairPollResult& parsed) {
  TTL_STORE.setToken(parsed.deviceToken);
  TTL_STORE.setUserDisplay(parsed.userDisplay);
  if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not store device token");
  displayFetchAttempted_ = !TTL_STORE.userDisplay().empty();
  backToMenu();
}

void TtlSyncActivity::maybeFetchDisplay() {
  if (displayFetchAttempted_) return;
  if (!TTL_STORE.hasToken() || !TTL_STORE.userDisplay().empty()) return;
  if (!wifiConnected() || !tlsHeapOk()) return;
  displayFetchAttempted_ = true;

  std::string body;
  int status = 0;
  bool overflow = false;
  HttpDownloader::FetchOptions options;
  options.bearer = TTL_STORE.token();
  options.accept = "application/json";
  options.statusOut = &status;
  constexpr size_t kMaxMe = 2048;
  yield();
  resetTaskWatchdogIfSubscribed();
  HttpDownloader::fetchUrl(
      ttl::ttlMeUrl(TTL_STORE.serverUrl()),
      [&](const uint8_t* data, const size_t len) {
        if (len > kMaxMe || body.size() > kMaxMe - len) {
          overflow = true;
          return false;
        }
        body.append(reinterpret_cast<const char*>(data), len);
        return true;
      },
      options);
  yield();
  resetTaskWatchdogIfSubscribed();
  if (overflow) return;
  if (status == 401) {
    TTL_STORE.setToken("");
    if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
    return;
  }
  std::string display;
  if (!ttl::ttlParseMeResponse(status, body, display) || display.empty()) return;
  TTL_STORE.setUserDisplay(display);
  if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not store account name");
}

void TtlSyncActivity::startPair() { connectThen(NetJob::Pair); }

void TtlSyncActivity::beginPair() {
  {
    RenderLock lock(*this);
    screen_ = Screen::Busy;
    busyJob_ = BusyJob::Pair;
    clearFetchCard();
    statusTitle_.clear();
    cancelRequested_ = false;
    goHomeRequested_ = false;
  }
  requestUpdateAndWait();
  if (!tlsHeapOk()) {
    showResult(false, false, "Low memory");
    return;
  }
  yield();
  resetTaskWatchdogIfSubscribed();
  const std::string deviceId = ttl::ttlFormatDeviceId(ESP.getEfuseMac());
  const std::string body = ttl::ttlBuildPairStartJson(deviceId);
  std::string response;
  int status = 0;
  HttpDownloader::postJson(ttl::ttlPairStartUrl(TTL_STORE.serverUrl()), body, response, &status);
  yield();
  resetTaskWatchdogIfSubscribed();
  const ttl::TtlPairStartResult parsed = ttl::ttlParsePairStart(status, response);
  if (!parsed.ok) {
    LOG_ERR("TTL", "pair start status %d", status);
    showResult(false, false, parsed.message.empty() ? "Could not pair" : parsed.message);
    return;
  }
  {
    RenderLock lock(*this);
    screen_ = Screen::Pair;
    pairCode_ = parsed.code;
    pollToken_ = parsed.pollToken;
    pairIntervalSec_ = parsed.intervalSeconds;
    pairHint_.clear();
    const uint32_t now = static_cast<uint32_t>(millis());
    nextPollMs_ = now + static_cast<uint32_t>(pairIntervalSec_) * 1000U;
    pairDeadlineMs_ = now + static_cast<uint32_t>(parsed.expiresInSeconds) * 1000U;
  }
  requestUpdate();
}

void TtlSyncActivity::pollPair() {
  nextPollMs_ = static_cast<uint32_t>(millis()) + static_cast<uint32_t>(pairIntervalSec_) * 1000U;
  if (pollToken_.empty()) return;
  if (!wifiConnected() || !tlsHeapOk()) {
    if (pairHint_ != "Network error") {
      pairHint_ = "Network error";
      requestUpdate();
    }
    return;
  }
  yield();
  resetTaskWatchdogIfSubscribed();
  const std::string body = ttl::ttlBuildPairPollJson(pollToken_);
  std::string response;
  int status = 0;
  HttpDownloader::postJson(ttl::ttlPairPollUrl(TTL_STORE.serverUrl()), body, response, &status);
  yield();
  resetTaskWatchdogIfSubscribed();
  // Wait a full interval after the blocking call so a slow TLS handshake cannot poll again immediately.
  nextPollMs_ = static_cast<uint32_t>(millis()) + static_cast<uint32_t>(pairIntervalSec_) * 1000U;
  const ttl::TtlPairPollResult parsed = ttl::ttlParsePairPoll(status, response);
  switch (parsed.kind) {
    case ttl::TtlPairPollKind::Pending:
      if (!pairHint_.empty()) {
        pairHint_.clear();
        requestUpdate();
      }
      return;
    case ttl::TtlPairPollKind::Paired:
      finishPair(parsed);
      return;
    case ttl::TtlPairPollKind::Expired:
      showPairExpired("Code expired");
      return;
    case ttl::TtlPairPollKind::Unknown:
      showPairExpired("Try a new code");
      return;
    case ttl::TtlPairPollKind::Retry:
      if (pairHint_ != parsed.message) {
        pairHint_ = parsed.message.empty() ? "Network error" : parsed.message;
        requestUpdate();
      }
      return;
    case ttl::TtlPairPollKind::Failed:
      clearPairSecrets();
      showResult(false, false, parsed.message.empty() ? "Could not pair" : parsed.message);
      return;
  }
}

void TtlSyncActivity::startSync() {
  if (!TTL_STORE.hasToken()) {
    showResult(false, false, "Pair with code");
    return;
  }
  connectThen(NetJob::Sync);
}

void TtlSyncActivity::startUploadSystemFiles() {
  if (!TTL_STORE.hasToken()) {
    showResult(false, false, "Pair with code");
    return;
  }
  if (ttl::ttlPendingSystemUploads().empty()) {
    showResult(true, false, "Nothing new to upload");
    return;
  }
  connectThen(NetJob::Upload);
}

void TtlSyncActivity::runUploadSystemFiles() {
  {
    RenderLock lock(*this);
    screen_ = Screen::Busy;
    busyJob_ = BusyJob::Upload;
    clearFetchCard();
    statusTitle_ = "Uploading";
  }
  requestUpdateAndWait();

  const auto pending = ttl::ttlPendingSystemUploads();
  if (pending.empty()) {
    showResult(true, false, "Nothing new to upload");
    return;
  }

  int uploaded = 0;
  for (const auto& file : pending) {
    std::string body;
    if (!Storage.readFileToString("TTL", file.path, 32 * 1024, body)) {
      showResult(false, false, "Could not read file");
      return;
    }
    std::string response;
    int status = 0;
    const std::string url = ttl::ttlSystemFilesUrl(TTL_STORE.serverUrl(), file.filename);
    const std::vector<HttpDownloader::Header> headers = {
        {"Authorization", "Bearer " + TTL_STORE.token()},
        {"X-Firmware-Version", ttl::kVersionNumber},
    };
    const bool ok = HttpDownloader::postBody(url, body, "text/plain; charset=utf-8", headers, response, &status);
    if (!ok) {
      showResult(false, false, status > 0 ? "Upload failed" : "Network error");
      return;
    }
    if (std::strcmp(file.filename, "crash_report.txt") == 0) Storage.remove(file.path);
    ttl::ttlMarkSystemFileUploaded(file.filename);
    ++uploaded;
  }

  char message[48];
  std::snprintf(message, sizeof(message), "Uploaded %d file%s", uploaded, uploaded == 1 ? "" : "s");
  showResult(true, false, message);
}

void TtlSyncActivity::startUpdateCheck() { connectThen(NetJob::Update); }

void TtlSyncActivity::runSync(const bool fetch) {
  {
    RenderLock lock(*this);
    screen_ = Screen::Busy;
    busyJob_ = BusyJob::Sync;
    fetchRun_ = fetch;
    card_ = {};
    phase_ = TtlSyncPhase::Manifest;
    index_ = 0;
    bookTotal_ = 0;
    statusTitle_.clear();
    bytes_ = 0;
    total_ = 0;
    cancelRequested_ = false;
    goHomeRequested_ = false;
    lastPaintMs_ = millis();
  }
  requestUpdateAndWait();

  TtlSyncCallbacks callbacks;
  callbacks.ctx = this;
  callbacks.cancel = &cancelRequested_;
  callbacks.onStatus = [](const TtlSyncStatus& status, void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    {
      RenderLock lock(*self);
      self->phase_ = status.phase;
      self->index_ = status.index;
      self->bookTotal_ = status.total;
      self->statusTitle_ = status.title;
      self->card_ = status.card;
    }
    self->requestUpdateAndWait();
  };
  callbacks.applyScript = [](void* ctx, const int32_t script) {
    static_cast<TtlSyncActivity*>(ctx)->applyScript(script);
  };
  callbacks.releaseMemory = [](void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    RenderLock lock(*self);
    if (auto* fcm = self->renderer.getFontCacheManager()) fcm->releaseSdFontCaches();
  };
  callbacks.onProgress = [](const size_t got, const size_t expected, void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->bytes_ = got;
    self->total_ = expected;
  };
  callbacks.pump = [](void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->mappedInput.update(true);
    if (self->mappedInput.isPressed(MappedInputManager::Button::Back) ||
        self->mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      self->cancelRequested_ = true;
    }
    if (self->mappedInput.wasHomeGesture()) {
      self->cancelRequested_ = true;
      self->goHomeRequested_ = true;
    }
    if (millis() - self->lastPaintMs_ >= 5000) {
      self->lastPaintMs_ = millis();
      self->requestUpdate(true);
    }
  };

  TtlSyncRunResult result = fetch ? ttlRunAppFetch(fetchApp_, callbacks) : ttlRunSync(callbacks);
  // The pump callback sets goHomeRequested_ on the home gesture. cppcheck does
  // not follow that function pointer, so it treats the flag as still false.
  // cppcheck-suppress knownConditionTrueFalse
  if (goHomeRequested_) {
    onGoHome(HomeMenuItem::TTL);
    return;
  }
  // Deliver Now done (or stopped on low memory): restart on a fresh heap into the app, or the resume.
  if (fetch && wifiUsed_ && !result.cancelled && (result.ok || Storage.exists(ttl::kFetchRetryPath))) {
    WiFi.disconnect(false);
    delay(30);
    silentRestartToApp();
  }
  if (!result.cancelled && !result.items.empty()) {
    // A book sync lists the books it just saved (fetch runs list none).
    showItems("New books", std::move(result.items));
    return;
  }
  showResult(result.ok, result.cancelled, result.message);
}

TtlOtaCallbacks TtlSyncActivity::otaCallbacks() {
  TtlOtaCallbacks callbacks;
  callbacks.ctx = this;
  callbacks.cancel = &cancelRequested_;
  callbacks.onProgress = [](const int percent, void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->progressPercent_ = percent;
    self->requestUpdate(true);
  };
  callbacks.pump = [](void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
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
  return callbacks;
}

void TtlSyncActivity::checkForUpdate() {
  {
    RenderLock lock(*this);
    screen_ = Screen::Busy;
    busyJob_ = BusyJob::Check;
    clearFetchCard();
    statusTitle_.clear();
    bookTotal_ = 0;
    cancelRequested_ = false;
    goHomeRequested_ = false;
    lastPaintMs_ = millis();
  }
  requestUpdateAndWait();

  const TtlOtaCheckResult result = ttlCheckFirmwareUpdate(otaCallbacks());
  // The pump callback sets goHomeRequested_ on the home gesture. cppcheck does
  // not follow that function pointer, so it treats the flag as still false.
  // cppcheck-suppress knownConditionTrueFalse
  if (goHomeRequested_) {
    onGoHome(HomeMenuItem::TTL);
    return;
  }
  switch (result.kind) {
    case TtlOtaCheckKind::UpToDate:
      showNotice("Up to date", ttl::kVersionLabel);
      return;
    case TtlOtaCheckKind::Cancelled:
      showResult(false, true, "Stopped");
      return;
    case TtlOtaCheckKind::Failed:
      showNotice("Update failed", result.message.empty() ? "Network error" : result.message);
      return;
    case TtlOtaCheckKind::Available:
      break;
  }
  {
    RenderLock lock(*this);
    pending_ = result.manifest;
    offerVersion_ = ttl::ttlVersionLabel(pending_.version);
    offerSize_ = ttl::ttlFormatFirmwareSize(pending_.size);
    offerNotes_ = pending_.notes;
    screen_ = Screen::Offer;
  }
  requestUpdate();
}

void TtlSyncActivity::startInstall() {
  const ttl::TtlFirmwareManifest manifest = pending_;
  {
    RenderLock lock(*this);
    screen_ = Screen::Busy;
    busyJob_ = BusyJob::Install;
    statusTitle_.clear();
    bookTotal_ = 0;
    progressPercent_ = 0;
    cancelRequested_ = false;
    goHomeRequested_ = false;
    lastPaintMs_ = millis();
  }
  requestUpdateAndWait();

  const TtlOtaInstallResult result = ttlInstallFirmwareUpdate(manifest, otaCallbacks());
  // cppcheck-suppress knownConditionTrueFalse
  if (goHomeRequested_) {
    onGoHome(HomeMenuItem::TTL);
    return;
  }
  switch (result.kind) {
    case TtlOtaInstallKind::Ok:
      showNotice("Update complete. Rebooting...", "");
      requestUpdateAndWait();
      delay(1500);
      ESP.restart();
      return;
    case TtlOtaInstallKind::Cancelled:
      showResult(false, true, "Stopped");
      return;
    case TtlOtaInstallKind::Failed:
      showNotice("Update failed", result.message.empty() ? "Could not flash" : result.message);
      return;
  }
}

void TtlSyncActivity::render(RenderLock&& lock) {
  switch (screen_) {
    case Screen::Menu:
    case Screen::Items:
      UiListActivity::render(std::move(lock));
      return;
    case Screen::Busy:
    case Screen::Offer:
    case Screen::Result:
    case Screen::Pair:
    case Screen::PairExpired:
      break;
  }

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int centerY = (pageHeight - lineHeight) / 2;
  const int side = metrics.contentSidePadding;
  renderer.clearScreen();
  if (screen_ == Screen::Busy && fetchRun_ && !card_.empty()) {
    // Fetch run, one card at a time: "x / y" in the top bar, the app's card below.
    char count[24] = "";
    if (bookTotal_ > 0) std::snprintf(count, sizeof(count), "%d / %d", index_, bookTotal_);
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight},
                   card_.heading.empty() ? fetchTitle_.c_str() : card_.heading.c_str(), count[0] ? count : nullptr);
    const int top = metrics.topPadding + metrics.headerHeight;
    drawFetchCard(renderer, 0, top, pageWidth, std::max(1, pageHeight - top - metrics.buttonHintsHeight), card_);
    const auto labels = mappedInput.mapLabels(tr(STR_CANCEL), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }
  drawChrome();

  if (screen_ == Screen::Busy) {
    const char* heading = "Syncing";
    switch (busyJob_) {
      case BusyJob::Sync:
        if (phase_ == TtlSyncPhase::Manifest) heading = fetchRun_ ? fetchHeading_.c_str() : "Book list";
        break;
      case BusyJob::Check:
        heading = "Checking";
        break;
      case BusyJob::Install:
        heading = "Installing";
        break;
      case BusyJob::Pair:
        heading = "Pairing";
        break;
      case BusyJob::Upload:
        heading = "Uploading";
        break;
    }
    if (fetchRun_ && fetchIcon_) {  // One Sync running an app: its icon and name
      apps::drawIconName(renderer, UI_10_FONT_ID, side, centerY - lineHeight * 2 - apps::kIconSize / 2,
                         pageWidth - 2 * side, fetchIcon_, heading, /*centred=*/true);
    } else {
      renderer.drawCenteredText(UI_10_FONT_ID, centerY - lineHeight * 2, heading, true, EpdFontFamily::BOLD);
    }
    if (busyJob_ == BusyJob::Sync || busyJob_ == BusyJob::Upload) {
      if (!statusTitle_.empty()) {
        renderer.drawCenteredText(UI_10_FONT_ID, centerY, statusTitle_.c_str());
      } else if (bookTotal_ > 0) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%d / %d", index_, bookTotal_);
        renderer.drawCenteredText(UI_10_FONT_ID, centerY, buf);
      }
    }
    if (busyJob_ != BusyJob::Check && busyJob_ != BusyJob::Upload) {
      int percent = 0;
      if (busyJob_ == BusyJob::Install) {
        percent = progressPercent_.load();
      } else {
        const size_t total = total_.load();
        if (total > 0) percent = static_cast<int>((bytes_.load() * 100) / total);
      }
      if (percent > 100) percent = 100;
      GUI.drawProgressBar(
          renderer,
          Rect{side, centerY + lineHeight + metrics.verticalSpacing, pageWidth - side * 2, metrics.progressBarHeight},
          percent, 100);
    }
    const auto labels = mappedInput.mapLabels(tr(STR_CANCEL), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  } else if (screen_ == Screen::Offer) {
    int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing * 2;
    renderer.drawCenteredText(UI_10_FONT_ID, y, "Update available", true, EpdFontFamily::BOLD);
    y += lineHeight + metrics.verticalSpacing;
    renderer.drawCenteredText(UI_10_FONT_ID, y, offerVersion_.c_str());
    y += lineHeight + metrics.verticalSpacing;
    renderer.drawCenteredText(UI_10_FONT_ID, y, offerSize_.c_str());
    y += lineHeight + metrics.verticalSpacing;
    const int hintTop = pageHeight - metrics.buttonHintsHeight;
    if (!offerNotes_.empty() && y < hintTop) {
      const Rect notes{side, y, pageWidth - side * 2, hintTop - y};
      UITheme::drawCenteredWrappedText(renderer, notes, UI_10_FONT_ID, offerNotes_.c_str(), 3, true,
                                       EpdFontFamily::REGULAR, UITheme::TextVerticalAlignment::TOP);
    }
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "Install", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  } else if (screen_ == Screen::Result) {
    const char* heading = "Failed";
    if (!resultHeading_.empty())
      heading = resultHeading_.c_str();
    else if (resultOk_)
      heading = "Done";
    else if (resultCancelled_)
      heading = "Stopped";
    const Rect head{side, centerY - lineHeight, pageWidth - side * 2, lineHeight * 2};
    UITheme::drawCenteredWrappedText(renderer, head, UI_10_FONT_ID, heading, 2, true, EpdFontFamily::BOLD,
                                     UITheme::TextVerticalAlignment::TOP);
    if (!resultMessage_.empty()) {
      renderer.drawCenteredText(UI_10_FONT_ID, centerY + metrics.verticalSpacing, resultMessage_.c_str());
    }
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  } else if (screen_ == Screen::Pair) {
    drawBigText(renderer, pairCode_, centerY - lineHeight);
    const int hintTop = pageHeight - metrics.buttonHintsHeight;
    int y = centerY + lineHeight;
    const Rect instruction{side, y, pageWidth - side * 2, lineHeight * 2};
    UITheme::drawCenteredWrappedText(renderer, instruction, UI_12_FONT_ID, kPairInstruction, 2, true,
                                     EpdFontFamily::REGULAR, UITheme::TextVerticalAlignment::TOP);
    y += lineHeight * 2;
    if (!pairHint_.empty() && y < hintTop) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, pairHint_.c_str());
    }
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  } else if (screen_ == Screen::PairExpired) {
    const char* heading = pairNotice_.empty() ? "Code expired" : pairNotice_.c_str();
    renderer.drawCenteredText(UI_12_FONT_ID, centerY - lineHeight, heading, true, EpdFontFamily::BOLD);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "New code", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer();
}
