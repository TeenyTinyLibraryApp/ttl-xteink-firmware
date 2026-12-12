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
#include "ttl/TtlSyncSession.h"

// Full-page TTL Sync. Replacing Home frees the reader heap before any TLS call.
class TtlSyncActivity final : public UiListActivity {
 public:
  explicit TtlSyncActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string fetchApp = "",
                           bool fetchResume = false, uint8_t autoStart = 0);

  bool preventAutoSleep() override { return screen_ == Screen::Busy || screen_ == Screen::Pair; }
  bool skipLoopDelay() override { return screen_ == Screen::Busy; }
  void onEnter() override;
  void onExit() override;
  void render(RenderLock&&) override;

 private:
  enum class Screen { Menu, Busy, Result, Offer, Pair, PairExpired, Items };
  enum class BusyJob { Sync, Check, Install, Pair, Upload };
  enum class NetJob { Sync, Fetch, Update, Pair, Upload };
  enum class Row { Pair, Sync, Upload, Server, SignOut, Update };
  static constexpr int kRows = 5;  // signed in: Sync, Upload, Server, Sign out, Update (Pair instead of Upload out)
  static constexpr int kMaxRows = kRows;

  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  bool handleCustomInput() override;
  const char* headerTitle() const override {
    return screen_ == Screen::Items ? itemsHeading_.c_str() : "Teeny Tiny Library";
  }

  Row rowAt(int index) const;
  static const char* rowLabel(Row row);
  std::string rowValue(Row row) const;
  void editServer();
  void startSync();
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
  void startUpdateCheck();
  void showFirmwareAlert();
  void applyScript(int32_t script);  // loads the script font a fetch stage asked for
  void checkForUpdate();
  void startInstall();
  void connectThen(NetJob job);
  void runNetJob(NetJob job);
  void backToMenu();
  void showResult(bool ok, bool cancelled, const std::string& message);
  void showNotice(const char* heading, const std::string& message);
  TtlOtaCallbacks otaCallbacks();
  bool wifiConnected() const;

  Screen screen_ = Screen::Menu;
  BusyJob busyJob_ = BusyJob::Sync;
  TtlSyncPhase phase_ = TtlSyncPhase::Manifest;
  int index_ = 0;
  int bookTotal_ = 0;
  std::string statusTitle_;
  std::atomic<size_t> bytes_{0};
  std::atomic<size_t> total_{0};
  std::atomic<int> progressPercent_{0};
  bool cancelRequested_ = false;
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
  std::string fetchApp_;  // app fetch run (Deliver Now); empty = the TTL Sync menu
  bool fetchResume_ = false;
  uint8_t autoStart_ = 0;               // update alerts: 1 = sync, 2 = firmware check, once on enter
  std::string fetchTitle_;              // the app's name
  std::string fetchHeading_;            // "<name> list" while the first queue runs
  const uint8_t* fetchIcon_ = nullptr;  // the app's icon beside it
  uint8_t fetchIconBits_[apps::kIconBytes] = {};
  TtlFetchCard card_;  // what a fetch run is downloading
  bool openReaderOnExit_ = false;
  std::string itemsHeading_;
  std::vector<TtlSyncItem> items_;
  std::vector<freeink::ui::ListItem> itemRows_;

  std::string rowValues_[kMaxRows];
  freeink::ui::ListItem rowItems_[kMaxRows]{};
};
