// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "apps/AppIconBits.h"
#include "components/FetchCardView.h"
#include "ttl/TtlOtaSession.h"
#include "ttl/TtlSyncJob.h"
#include "ttl/TtlSyncSession.h"

// Full-page TTL Sync job runner: One Sync, firmware check, upload, pairing (started from Settings > Teeny Tiny
// Library or an update alert) and app fetch runs. It has no menu of its own; Back on its result closes it.
// Replacing Home frees the reader heap before any TLS call.
class TtlSyncActivity final : public UiListActivity {
 public:
  static constexpr uint8_t kJobSync = ttl::kSyncJobOneSync;
  static constexpr uint8_t kJobUpdate = ttl::kSyncJobFirmwareCheck;
  static constexpr uint8_t kJobUpload = ttl::kSyncJobUpload;
  static constexpr uint8_t kJobPair = ttl::kSyncJobPair;
  static constexpr uint8_t kJobAppUpdate = ttl::kSyncJobAppUpdate;  // apps leg only, no books or feeds

  explicit TtlSyncActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string fetchApp = "",
                           bool fetchResume = false, uint8_t autoStart = 0);

  bool preventAutoSleep() override { return screen_ == Screen::Busy || screen_ == Screen::Pair; }
  bool skipLoopDelay() override { return screen_ == Screen::Busy; }
  void onEnter() override;
  void onExit() override;
  void render(RenderLock&&) override;

 private:
  enum class Screen { Busy, Result, Offer, Pair, PairExpired, Items };
  enum class BusyJob { Sync, Check, Install, Pair, Upload };
  enum class NetJob { Sync, Fetch, Update, Pair, Upload, AppUpdate };

  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  // What Back / Confirm do on this screen: the button hints, and the tap buttons on touch boards.
  struct Keys {
    const char* back;
    const char* confirm;
  };
  Keys keys() const;
  void drawKeys();
  void pollCancel();
  bool skipOffered() const;
  const char* headerTitle() const override {
    return screen_ == Screen::Items ? itemsHeading_.c_str() : "Teeny Tiny Library";
  }

  void startSync();
  void startAppUpdate();
  void runAppUpdate();
  void startUploadSystemFiles();
  void runUploadSystemFiles();
  void runSync(bool fetch);
  void clearFetchCard() {  // a non-fetch job must not paint the last fetch card
    fetchRun_ = false;
    card_ = {};
  }
  void showItems(const char* heading, std::vector<TtlSyncItem> items);
  void openItem(int index);
  void startPair();
  void beginPair();
  void pollPair();
  void finishPair(const ttl::TtlPairPollResult& parsed);
  void showPairExpired(const char* message);
  void clearPairSecrets();
  void maybeFetchDisplay();
  bool tlsHeapOk() const;
  static void releaseFontCaches(void* ctx);
  void startUpdateCheck();
  void applyScript(int32_t script);  // loads the script font a fetch stage asked for
  void checkForUpdate();
  void startInstall();
  void connectThen(NetJob job);
  void runNetJob(NetJob job);
  void showResult(bool ok, bool cancelled, const std::string& message);
  // Back / OK from a fetch started by an app's Sync now returns to that app, not device Home.
  void leaveSync();
  void showNotice(const char* heading, const std::string& message);
  TtlOtaCallbacks otaCallbacks();
  bool wifiConnected() const;

  Screen screen_ = Screen::Busy;
  BusyJob busyJob_ = BusyJob::Sync;
  TtlSyncPhase phase_ = TtlSyncPhase::Manifest;
  int index_ = 0;
  int bookTotal_ = 0;
  std::string statusTitle_;
  std::atomic<size_t> bytes_{0};
  std::atomic<size_t> total_{0};
  std::atomic<int> progressPercent_{0};
  bool cancelRequested_ = false;
  bool skipRequested_ = false;  // Skip the book or article being synced now (Confirm key / Skip tap button)
  bool goHomeRequested_ = false;
  uint32_t lastPaintMs_ = 0;
  bool resultOk_ = false;
  bool resultCancelled_ = false;
  std::string resultHeading_;
  std::string resultMessage_;
  bool wifiUsed_ = false;
  ttl::TtlFirmwareManifest pending_;
  std::string offerVersion_;
  std::string offerSize_;
  std::string offerNotes_;
  int pairIntervalSec_ = 5;
  uint32_t nextPollMs_ = 0;
  uint32_t pairDeadlineMs_ = 0;
  std::string pairCode_;
  std::string pollToken_;
  std::string pairHint_;
  std::string pairNotice_;
  bool displayFetchAttempted_ = false;
  bool fetchRun_ = false;
  std::string fetchApp_;  // app fetch run (Deliver Now); empty = the autoStart job
  bool fetchResume_ = false;
  bool appUpdate_ = false;              // apps-only run: busy heading "Updating"
  uint8_t autoStart_ = 0;               // kJob*: run once on enter
  std::string fetchTitle_;              // the app's name
  std::string fetchHeading_;            // "<name> list" while the first queue runs
  const uint8_t* fetchIcon_ = nullptr;  // the app's icon beside it
  uint8_t fetchIconBits_[apps::kIconBytes] = {};
  TtlFetchCard card_;  // what a fetch run is downloading
  bool openReaderOnExit_ = false;
  bool leaveToHome_ = false;  // Home gesture asked for device Home; do not bounce back to the app
  std::string itemsHeading_;
  std::vector<TtlSyncItem> items_;
  std::vector<freeink::ui::ListItem> itemRows_;
};
