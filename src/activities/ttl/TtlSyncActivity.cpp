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
#include "activities/ttl/TtlHomeActivity.h"
#include "apps/AppIcon.h"
#include "components/BigText.h"
#include "components/TouchActionBar.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"
#include "tta/TtaAppHook.h"
#include "tta/TtaFetchPlan.h"
#include "tta/TtaRegistry.h"
#include "ttl/TtlAppSync.h"
#include "ttl/TtlRedesignUi.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSyncNet.h"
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
      autoStart_(autoStart) {}

void TtlSyncActivity::onEnter() {
  maybeFetchDisplay();
  UiListActivity::onEnter();
  if (fetchApp_.empty()) {
    switch (std::exchange(autoStart_, 0)) {
      case kJobUpdate:
        startUpdateCheck();
        return;
      case kJobUpload:
        startUploadSystemFiles();
        return;
      case kJobPair:
        startPair();
        return;
      case kJobAppUpdate:
        startAppUpdate();
        return;
      default:
        startSync();
        return;
    }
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

int TtlSyncActivity::listCount() const { return static_cast<int>(itemRows_.size()); }

// Drops the SD font caches this screen can rebuild: the heap gate of every sync, OTA and upload step.
void TtlSyncActivity::releaseFontCaches(void* ctx) {
  auto* self = static_cast<TtlSyncActivity*>(ctx);
  RenderLock lock(*self);
  if (auto* fcm = self->renderer.getFontCacheManager()) fcm->releaseSdFontCaches();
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
    } else if (!fetchApp_.empty() && !leaveToHome_) {
      silentRestartToApp();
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

// While a blocking job runs: Back (held or pressed), the Cancel tap button, or Home stops it.
void TtlSyncActivity::pollCancel() {
  mappedInput.update(true);
  const Keys k = keys();
  if (mappedInput.isPressed(MappedInputManager::Button::Back) ||
      mappedInput.wasPressed(MappedInputManager::Button::Back) ||
      touch_action_bar::tapped(renderer, mappedInput, k.back, k.confirm) == touch_action_bar::Tap::Back) {
    cancelRequested_ = true;
  }
  if (skipOffered() &&
      (mappedInput.wasPressed(MappedInputManager::Button::Confirm) ||
       touch_action_bar::tapped(renderer, mappedInput, k.back, k.confirm) == touch_action_bar::Tap::Confirm)) {
    skipRequested_ = true;
    requestUpdate(true);
  }
  if (mappedInput.wasHomeGesture()) {
    cancelRequested_ = true;
    goHomeRequested_ = true;
  }
}

// Skip is offered while books or articles are syncing (not for update checks, installs, uploads).
bool TtlSyncActivity::skipOffered() const {
  return screen_ == Screen::Busy && busyJob_ == BusyJob::Sync && !appUpdate_;
}

TtlSyncActivity::Keys TtlSyncActivity::keys() const {
  switch (screen_) {
    case Screen::Busy:
      return skipOffered() ? Keys{tr(STR_CANCEL), "Skip"} : Keys{tr(STR_CANCEL), nullptr};
    case Screen::Offer:
      return {tr(STR_BACK), "Install"};
    case Screen::Result:
      // Back and Confirm both close it; touch boards get one clear OK button (the header keeps Back).
      if (resultMessage_ == "Pair with code") return Keys{tr(STR_BACK), "Pair"};
      if ((busyJob_ == BusyJob::Check || busyJob_ == BusyJob::Install) && !resultOk_)
        return Keys{tr(STR_BACK), "Check again"};
      if (busyJob_ == BusyJob::Check || busyJob_ == BusyJob::Install) return Keys{tr(STR_BACK), "Done"};
      return mappedInput.hasTouch() ? Keys{"Done", "Open"} : Keys{tr(STR_BACK), "Done"};
    case Screen::Pair:
      return {mappedInput.hasTouch() ? "Cancel" : tr(STR_BACK), nullptr};
    case Screen::PairExpired:
      return {tr(STR_BACK), "New code"};
    case Screen::Items:
      break;
  }
  return {nullptr, nullptr};
}

void TtlSyncActivity::drawKeys() {
  const Keys k = keys();
  touch_action_bar::draw(renderer, mappedInput, k.back, k.confirm);
}

void TtlSyncActivity::leaveSync() {
  if (!fetchApp_.empty() && !leaveToHome_) {
    activityManager.goToInstalledApp(fetchApp_);
    return;
  }
  finish();
}

bool TtlSyncActivity::handleCustomInput() {
  using Tap = touch_action_bar::Tap;
  const Keys k = keys();
  const Tap tap = touch_action_bar::tapped(renderer, mappedInput, k.back, k.confirm);
  const bool back = tap == Tap::Back || mappedInput.wasReleased(MappedInputManager::Button::Back);
  const bool confirm = tap == Tap::Confirm || mappedInput.wasReleased(MappedInputManager::Button::Confirm);
  switch (screen_) {
    case Screen::Items:
      if (back) {
        leaveSync();
        return true;
      }
      return false;
    case Screen::Pair:
      if (back) {
        leaveSync();
        return true;
      }
      if (static_cast<int32_t>(static_cast<uint32_t>(millis()) - pairDeadlineMs_) >= 0) {
        showPairExpired("Code expired");
        return true;
      }
      if (static_cast<int32_t>(static_cast<uint32_t>(millis()) - nextPollMs_) >= 0) pollPair();
      return true;
    case Screen::PairExpired:
      if (confirm) {
        startPair();
        return true;
      }
      if (back) leaveSync();
      return true;
    case Screen::Busy:
      if (tap == Tap::Back || mappedInput.wasPressed(MappedInputManager::Button::Back) ||
          mappedInput.isPressed(MappedInputManager::Button::Back)) {
        cancelRequested_ = true;
      }
      return true;
    case Screen::Offer:
      if (confirm) {
        startInstall();
        return true;
      }
      if (back) leaveSync();
      return true;
    case Screen::Result:
      if (confirm && resultMessage_ == "Pair with code") {
        startPair();
        return true;
      }
      if (confirm && (busyJob_ == BusyJob::Check || busyJob_ == BusyJob::Install) && !resultOk_) {
        checkForUpdate();
        return true;
      }
      if (back || confirm) leaveSync();
      return true;
  }
  return true;
}

void TtlSyncActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  fui::ListProps itemProps;
  itemProps.items = itemRows_.data();
  itemProps.count = static_cast<uint16_t>(itemRows_.size());
  itemProps.action = ACTION_ROW;
  itemProps.inputMask = fui::InputTouch;
  syncListViewport(screen, itemProps);
  screen.list(itemProps);
}

void TtlSyncActivity::activateIndex(const int index) {
  if (screen_ != Screen::Items) return;
  app.clearTapFlash();
  openItem(index);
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
    case NetJob::AppUpdate:
      runAppUpdate();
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
  showResult(true, false, "Paired");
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

// App update: only the apps leg, which installs the build the user pinned. One Sync would also sync books,
// every feed app (News, Blogs, Magazine) and reading state, which the user did not ask for.
void TtlSyncActivity::startAppUpdate() {
  if (!TTL_STORE.hasToken()) {
    showResult(false, false, "Pair with code");
    return;
  }
  connectThen(NetJob::AppUpdate);
}

void TtlSyncActivity::runAppUpdate() {
  {
    RenderLock lock(*this);
    screen_ = Screen::Busy;
    busyJob_ = BusyJob::Sync;
    appUpdate_ = true;
    fetchRun_ = false;
    card_ = {};
    phase_ = TtlSyncPhase::Manifest;
    index_ = 0;
    bookTotal_ = 0;
    statusTitle_.clear();
    bytes_ = 0;
    total_ = 0;
    cancelRequested_ = false;
    skipRequested_ = false;
    goHomeRequested_ = false;
    lastPaintMs_ = millis();
  }
  requestUpdateAndWait();

  TtlSyncRunResult result;
#if TTA_ENABLED
  TtlSyncCallbacks callbacks;
  callbacks.ctx = this;
  callbacks.cancel = &cancelRequested_;
  callbacks.releaseMemory = releaseFontCaches;
  callbacks.onProgress = [](const size_t got, const size_t expected, void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->bytes_ = got;
    self->total_ = expected;
  };
  callbacks.pump = [](void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->pollCancel();
    if (millis() - self->lastPaintMs_ >= 5000) {
      self->lastPaintMs_ = millis();
      self->requestUpdate(true);
    }
  };
  const TtlAppSyncResult apps = ttlRunAppSync(callbacks, TTL_STORE.token());
  result.cancelled = apps.cancelled;
  result.failed = apps.failed;
  result.message = apps.message;
  result.ok = apps.failed == 0 && !apps.cancelled;
  if (apps.unauthorized) {
    TTL_STORE.setToken("");
    if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
    result.ok = false;
    result.message = "Pair with code";
  }
  // cppcheck-suppress knownConditionTrueFalse
  if (goHomeRequested_) {
    leaveToHome_ = true;
    onGoHome(HomeMenuItem::SETTINGS_MENU);
    return;
  }
#else
  result.message = "Not supported";
#endif
  showResult(result.ok, result.cancelled, result.message);
}

namespace {
// Why a request ended with status 0 (no HTTP reply): DNS, the Wi-Fi link, or the TCP/TLS connection. Status 0 alone
// hid the cause of the 23 Dec 2026 X4 system-file upload failures (each try ~18-19 s, the lwIP DNS timeout), so the
// sync log now records the failing step, how long it took, and the Wi-Fi state.
std::string uploadFailureDetail(const std::string& url, const uint32_t elapsedMs) {
  std::string host = url;
  const size_t scheme = host.find("://");
  if (scheme != std::string::npos) host.erase(0, scheme + 3);
  host.resize(std::min(host.size(), host.find_first_of("/:?")));
  char buf[128];
  const int wifi = static_cast<int>(WiFi.status());
  const std::string ip = WiFi.localIP().toString().c_str();
  IPAddress resolved;
  const uint32_t dnsStart = millis();
#if defined(SIMULATOR)
  // The simulator's WiFi stub has no DNS lookup.
  (void)host;
  const std::string dnsServer = "-";
  const bool dnsOk = wifi == WL_CONNECTED;
#else
  const std::string dnsServer = WiFi.dnsIP().toString().c_str();
  const bool dnsOk = wifi == WL_CONNECTED && WiFi.hostByName(host.c_str(), resolved) == 1;
#endif
  const uint32_t dnsMs = millis() - dnsStart;
  if (wifi != WL_CONNECTED) {
    std::snprintf(buf, sizeof(buf), " %lu ms net=wifi-down wifi=%d", static_cast<unsigned long>(elapsedMs), wifi);
  } else if (!dnsOk) {
    std::snprintf(buf, sizeof(buf), " %lu ms net=dns-failed dns=%lu ms ip=%s dnssrv=%s rssi=%d",
                  static_cast<unsigned long>(elapsedMs), static_cast<unsigned long>(dnsMs), ip.c_str(),
                  dnsServer.c_str(), static_cast<int>(WiFi.RSSI()));
  } else {
    std::snprintf(buf, sizeof(buf), " %lu ms net=connect/tls-failed dns=%lu ms rssi=%d",
                  static_cast<unsigned long>(elapsedMs), static_cast<unsigned long>(dnsMs),
                  static_cast<int>(WiFi.RSSI()));
  }
  return buf;
}
}  // namespace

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

  // Same heap gate as sync and OTA: free the font caches before the file and the TLS session take their blocks,
  // and retry once when no reply came (status 0), which is how a TLS session that could not allocate fails.
  ttlsync::HeapGate gate;
  gate.ctx = this;
  gate.release = releaseFontCaches;
  int uploaded = 0;
  for (const auto& file : pending) {
    if (!ttlsync::prepareHeap(gate, ttlsync::heapReady, "upload")) {
      showResult(false, false, "Low memory");
      return;
    }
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
    bool ok = false;
    for (int attempt = 1; attempt <= 2 && !ok; ++attempt) {
      if (attempt == 2 && (status != 0 || !ttlsync::waitForHeapWith(gate, ttlsync::heapReady))) break;
      const uint32_t startedMs = millis();
      ok = HttpDownloader::postBody(url, body, "text/plain; charset=utf-8", headers, response, &status);
      if (!ok) {
        const uint32_t elapsedMs = millis() - startedMs;
        ttlsync::logLine("upload " + std::string(file.filename) + " failed try=" + std::to_string(attempt) +
                         " http=" + std::to_string(status) + " " + ttlsync::heapHint() +
                         (status == 0 ? uploadFailureDetail(url, elapsedMs) : ""));
      }
    }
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
    skipRequested_ = false;
    goHomeRequested_ = false;
    lastPaintMs_ = millis();
  }
  requestUpdateAndWait();

  TtlSyncCallbacks callbacks;
  callbacks.ctx = this;
  callbacks.cancel = &cancelRequested_;
  callbacks.skip = &skipRequested_;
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
  callbacks.releaseMemory = releaseFontCaches;
  callbacks.onProgress = [](const size_t got, const size_t expected, void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->bytes_ = got;
    self->total_ = expected;
  };
  callbacks.pump = [](void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->pollCancel();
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
    leaveToHome_ = true;
    onGoHome(HomeMenuItem::SETTINGS_MENU);
    return;
  }
  // Deliver Now done (or stopped on low memory): restart on a fresh heap into the app, or the resume.
  if (fetch && wifiUsed_ && !result.cancelled && (result.ok || Storage.exists(ttl::kFetchRetryPath))) {
    WiFi.disconnect(false);
    delay(30);
    silentRestartToApp();
  }
  if (result.ok && !fetch) ttlNoteSyncDone();  // 0.20.0 TTL Home: last sync time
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
  callbacks.releaseMemory = releaseFontCaches;
  callbacks.cancel = &cancelRequested_;
  callbacks.onProgress = [](const int percent, void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->progressPercent_ = percent;
    self->requestUpdate(true);
  };
  callbacks.pump = [](void* ctx) {
    auto* self = static_cast<TtlSyncActivity*>(ctx);
    self->pollCancel();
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
    leaveToHome_ = true;
    onGoHome(HomeMenuItem::SETTINGS_MENU);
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
    leaveToHome_ = true;
    onGoHome(HomeMenuItem::SETTINGS_MENU);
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
    case Screen::Items:
      UiListActivity::render(std::move(lock));
      {
        renderer.clearScreen();
        ttl::ui::drawStatusStrip(renderer);
        ttl::ui::drawHeader(renderer, headerTitle() ? headerTitle() : "New books", "Sync complete");
        const int x = ttl::ui::kSide;
        const int w = renderer.getScreenWidth() - 2 * x;
        ttl::ui::drawSteps(renderer, x, ttl::ui::kHeaderBottom + 8, w, 3, true);
        int y = ttl::ui::kHeaderBottom + 8 + 66;
        y += ttl::ui::drawSectionLabel(renderer, x, y, "ADDED TO LIBRARY");
        {
          char cnt[24];
          std::snprintf(cnt, sizeof(cnt), "%d %s", static_cast<int>(items_.size()),
                        items_.size() == 1 ? "BOOK" : "BOOKS");
          const int cw = renderer.getTextWidth(SMALL_FONT_ID, cnt, EpdFontFamily::BOLD);
          renderer.drawText(SMALL_FONT_ID, x + w - cw, y - renderer.getLineHeight(SMALL_FONT_ID) - 6, cnt, true,
                            EpdFontFamily::BOLD);
        }
        const int sel = activeNav().selected.load();
        const int rowH = ttl::ui::kRowHeight;
        const int bottom = ttl::ui::contentBottom(renderer);
        const int fit = std::max(1, (bottom - y) / rowH);
        int top = activeNav().top;
        if (sel < top) top = sel;
        if (sel >= top + fit) top = sel - fit + 1;
        if (top < 0) top = 0;
        const uint8_t* bookIcon = apps::builtinIcon("Book");
        for (int i = 0; i < fit && top + i < static_cast<int>(items_.size()); ++i) {
          const int entry = top + i;
          ttl::ui::Row row;
          row.title = items_[entry].title.c_str();
          row.subtitle = items_[entry].subtitle.empty() ? nullptr : items_[entry].subtitle.c_str();
          row.icon = bookIcon;
          row.selected = entry == sel;
          ttl::ui::drawRow(renderer, x, y, w, rowH, row);
          y += rowH;
        }
        ttl::ui::drawHintBar(renderer, {"Back"}, {"Open"}, {"Up"}, {"Down"});
        if (mappedInput.hasTouch()) ttl::ui::drawActionButtons(renderer, "Done", "Open");
        renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      }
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
  if (screen_ == Screen::Busy && !card_.empty()) {
    // Fetch run, one card at a time: "x / y" in the top bar, the app's card below.
    char count[24] = "";
    if (bookTotal_ > 0) std::snprintf(count, sizeof(count), "%d / %d", index_, bookTotal_);
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight},
                   card_.heading.empty() ? fetchTitle_.c_str() : card_.heading.c_str(), count[0] ? count : nullptr);
    const int top = metrics.topPadding + metrics.headerHeight;
    drawFetchCard(renderer, 0, top, pageWidth, std::max(1, touch_action_bar::top(renderer) - top), card_);
    if (skipRequested_) {
      renderer.drawCenteredText(UI_10_FONT_ID, touch_action_bar::top(renderer) - lineHeight - 4, "Skipping...", true,
                                EpdFontFamily::BOLD);
    }
    drawKeys();
    renderer.displayBuffer();
    return;
  }
  drawChrome();
  if (busyJob_ == BusyJob::Sync && (screen_ == Screen::Busy || screen_ == Screen::Result)) {
    const int step = screen_ == Screen::Result ? (resultOk_ ? 3 : 0) : (phase_ == TtlSyncPhase::Download ? 2 : 1);
    renderer.fillRect(0, 0, pageWidth, ttl::ui::kHeaderBottom, false);
    ttl::ui::drawStatusStrip(renderer);
    ttl::ui::drawHeader(renderer, screen_ == Screen::Result ? "Sync" : "Syncing", "One Sync");
    ttl::ui::drawSteps(renderer, 20, ttl::ui::kHeaderBottom + 8, pageWidth - 40, step,
                       screen_ == Screen::Result && resultOk_);
  } else if (
             (screen_ == Screen::Busy || screen_ == Screen::Result || screen_ == Screen::Offer)) {
    renderer.fillRect(0, 0, pageWidth, ttl::ui::kHeaderBottom, false);
    ttl::ui::drawStatusStrip(renderer);
    ttl::ui::drawHeader(renderer, busyJob_ == BusyJob::Check || busyJob_ == BusyJob::Install ? "Firmware update"
                                                                                             : "Teeny Tiny Library");
  }

  if (screen_ == Screen::Busy && busyJob_ == BusyJob::Sync && card_.empty()) {
    const int x = ttl::ui::kSide;
    const int w = pageWidth - 2 * x;
    int y = ttl::ui::kHeaderBottom + 8 + 62;
    const bool manifest = phase_ == TtlSyncPhase::Manifest && !appUpdate_;
    y += ttl::ui::drawSectionLabel(renderer, x, y, appUpdate_ ? "APPS" : (manifest ? "LIBRARY" : "DOWNLOADING"));
    const char* title = !statusTitle_.empty()
                            ? statusTitle_.c_str()
                            : (manifest ? (fetchRun_ ? fetchHeading_.c_str() : "Book list") : "Syncing");
    const int titleFont = UI_12_FONT_ID;
    renderer.drawText(titleFont, x, y + 4, renderer.truncatedText(titleFont, title, w).c_str(), true,
                      EpdFontFamily::BOLD);
    y += renderer.getLineHeight(titleFont) + 14;
    const size_t total = total_.load();
    const size_t done = bytes_.load();
    int percent = total > 0 ? static_cast<int>((done * 100) / total) : 0;
    if (percent > 100) percent = 100;
    if (percent >= 100 && screen_ == Screen::Busy) percent = 99;  // still in progress
    ttl::ui::drawProgress(renderer, x, y, w, 14, percent);
    y += 26;
    char left[48] = "";
    if (total > 0) {
      char a[16];
      char b[16];
      ttl::ui::formatBytes(a, sizeof(a), done);
      ttl::ui::formatBytes(b, sizeof(b), total);
      std::snprintf(left, sizeof(left), "%s of %s", a, b);
    } else if (bookTotal_ > 0) {
      std::snprintf(left, sizeof(left), "%d / %d", index_, bookTotal_);
    }
    renderer.drawText(UI_10_FONT_ID, x, y, left);
    char pct[8];
    std::snprintf(pct, sizeof(pct), "%d%%", percent);
    renderer.drawText(UI_10_FONT_ID, x + w - renderer.getTextWidth(UI_10_FONT_ID, pct, EpdFontFamily::BOLD), y, pct,
                      true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(UI_10_FONT_ID) + 22;
    if (bookTotal_ > 0 && total > 0) {
      y += ttl::ui::drawSectionLabel(renderer, x, y, "THIS SYNC");
      char count[24];
      std::snprintf(count, sizeof(count), "%d of %d", index_, bookTotal_);
      y += ttl::ui::drawDetailRow(renderer, x, y, w, "Books", count);
    }
    if (skipRequested_) renderer.drawText(UI_10_FONT_ID, x, y + 6, "Skipping...", true, EpdFontFamily::BOLD);
    drawKeys();
    renderer.displayBuffer();
    return;
  }
  if (screen_ == Screen::Result &&
      (busyJob_ == BusyJob::Sync || busyJob_ == BusyJob::Check || busyJob_ == BusyJob::Install)) {
    const int x = ttl::ui::kSide;
    const int w = pageWidth - 2 * x;
    const bool firmware = busyJob_ == BusyJob::Check || busyJob_ == BusyJob::Install;
    const bool upToDate = resultHeading_ == "Up to date";
    const bool needsPair = resultMessage_ == "Pair with code";
    const char* heading = "Failed";
    if (!resultHeading_.empty())
      heading = resultHeading_.c_str();
    else if (resultOk_)
      heading = "Done";
    else if (resultCancelled_)
      heading = "Stopped";
    int y = ttl::ui::kHeaderBottom + (firmware ? 36 : 84);
    ttl::ui::drawHeroMark(renderer, pageWidth / 2, y, resultOk_ || upToDate);
    y += 72 + 18;
    renderer.drawCenteredText(UI_12_FONT_ID, y, needsPair ? (mappedInput.hasTouch() ? "This X4 Pro is not paired" : "This X4 is not paired") : heading, true,
                              EpdFontFamily::BOLD);
    y += renderer.getLineHeight(UI_12_FONT_ID) + 6;
    const char* sub = needsPair ? (mappedInput.hasTouch() ? "Pair this X4 Pro with your Teeny Tiny Library account to sync." : "Pair this X4 with your Teeny Tiny Library account to sync.")
                                : (upToDate ? "You have the latest firmware." : resultMessage_.c_str());
    if (sub && *sub && std::strcmp(sub, heading) != 0) {
      const Rect box{x, y, w, renderer.getLineHeight(UI_10_FONT_ID) * 2};
      UITheme::drawCenteredWrappedText(renderer, box, UI_10_FONT_ID, sub, 2, true, EpdFontFamily::REGULAR,
                                       UITheme::TextVerticalAlignment::TOP);
      y += renderer.getLineHeight(UI_10_FONT_ID) * 2 + 8;
    }
    y += 10;
    if (firmware) {
      y += ttl::ui::drawDetailRow(renderer, x, y, w, "Installed", ttl::kVersionLabel);
      y += ttl::ui::drawDetailRow(renderer, x, y, w, "Latest on server", upToDate ? ttl::kVersionLabel : "-");
      ttl::ui::drawDetailRow(renderer, x, y, w, "Result", heading);
    } else if (needsPair) {
      ttl::ui::Row row;
      row.title = "Pair with code";
      row.subtitle = "Settings > Teeny Tiny Library > Account";
      row.icon = apps::builtinIcon("Settings");
      row.selected = true;
      ttl::ui::drawRow(renderer, x, y, w, ttl::ui::kRowHeight, row);
      y += ttl::ui::kRowHeight;
      row.title = "Try again";
      row.subtitle = "Run One Sync again";
      row.icon = apps::builtinIcon("Refresh");
      row.selected = false;
      ttl::ui::drawRow(renderer, x, y, w, ttl::ui::kRowHeight, row);
    }
    drawKeys();
    renderer.displayBuffer();
    return;
  }
  if (screen_ == Screen::Busy) {
    const char* heading = "Syncing";
    switch (busyJob_) {
      case BusyJob::Sync:
        if (appUpdate_) {
          heading = "Updating";
        } else if (phase_ == TtlSyncPhase::Manifest) {
          heading = fetchRun_ ? fetchHeading_.c_str() : "Book list";
        }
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
      if (busyJob_ == BusyJob::Sync && skipRequested_) {
        renderer.drawCenteredText(UI_10_FONT_ID,
                                  centerY + lineHeight + metrics.verticalSpacing * 2 + metrics.progressBarHeight,
                                  "Skipping...", true, EpdFontFamily::BOLD);
      }
    }
    drawKeys();
  } else if (screen_ == Screen::Offer) {
    int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing * 2;
    renderer.drawCenteredText(UI_10_FONT_ID, y, "Update available", true, EpdFontFamily::BOLD);
    y += lineHeight + metrics.verticalSpacing;
    renderer.drawCenteredText(UI_10_FONT_ID, y, offerVersion_.c_str());
    y += lineHeight + metrics.verticalSpacing;
    renderer.drawCenteredText(UI_10_FONT_ID, y, offerSize_.c_str());
    y += lineHeight + metrics.verticalSpacing;
    const int hintTop = touch_action_bar::top(renderer);
    if (!offerNotes_.empty() && y < hintTop) {
      const Rect notes{side, y, pageWidth - side * 2, hintTop - y};
      UITheme::drawCenteredWrappedText(renderer, notes, UI_10_FONT_ID, offerNotes_.c_str(), 3, true,
                                       EpdFontFamily::REGULAR, UITheme::TextVerticalAlignment::TOP);
    }
    drawKeys();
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
    drawKeys();
  } else if (screen_ == Screen::Pair) {
    {
      renderer.fillRect(0, 0, pageWidth, ttl::ui::kHeaderBottom, false);
      ttl::ui::drawStatusStrip(renderer);
      ttl::ui::drawHeader(renderer, "Pair with code");
      ttl::ui::drawSectionLabel(renderer, side, ttl::ui::kHeaderBottom + 28, "YOUR PAIRING CODE");
    }
    drawBigText(renderer, pairCode_, centerY - lineHeight);
    const int hintTop = touch_action_bar::top(renderer);
    int y = centerY + lineHeight;
    const Rect instruction{side, y, pageWidth - side * 2, lineHeight * 2};
    UITheme::drawCenteredWrappedText(renderer, instruction, UI_12_FONT_ID, kPairInstruction, 2, true,
                                     EpdFontFamily::REGULAR, UITheme::TextVerticalAlignment::TOP);
    y += lineHeight * 2;
    if (!pairHint_.empty() && y < hintTop) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, pairHint_.c_str());
    }
    drawKeys();
  } else if (screen_ == Screen::PairExpired) {
    const char* heading = pairNotice_.empty() ? "Code expired" : pairNotice_.c_str();
    renderer.drawCenteredText(UI_12_FONT_ID, centerY - lineHeight, heading, true, EpdFontFamily::BOLD);
    drawKeys();
  }
  renderer.displayBuffer();
}
