// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "activities/Activity.h"
#include "components/NewsListView.h"
#include "tta/TtaHost.h"
#include "tta/TtaView.h"
#include "tta/TtaVm.h"

struct ThemeMetrics;

// Runs one installed Teeny Tiny App (opened from the Apps list). Lifecycle: load (manifest, memory
// cap, module), run on the main loop (button -> tta_on_button, then tta_on_draw records a display
// list; render() replays it; each call has a watchdog deadline), unload (tta_on_exit, values saved,
// VM freed). Back always leaves, so a broken app cannot trap the user; a trap stops only the app.
//
// Host API v2: also the app's list view (tta::ListView). The article list lives here, in a
// NewsListView, not in the app: open/doc requests are recorded during a wasm call and served
// right after it returns, so SD reads and text wrap never count against the call budget.
// `fromDoc` = reopened after reading a document: Back then goes to the Apps list.
class TtaAppActivity final : public Activity, private tta::ListView {
 public:
  TtaAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string appId, bool fromDoc = false)
      : Activity("TtaApp", renderer, mappedInput), appId_(std::move(appId)), fromDoc_(fromDoc) {}

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  bool start();
  void stop(const char* reason);
  void runFrame(int32_t button, int32_t kind);
  // Loads the requested list (render lock held). nullptr, or a short reason that stops the app.
  const char* serveListRequest();
  void showDocument();
  void drawRows(const ThemeMetrics& metrics, int width) const;

  // tta::ListView
  void openList(std::string_view index, int32_t source, int32_t row) override;
  void navigate(tta::ViewNav kind, int32_t direction) override;
  int32_t query(tta::ViewQuery which) const override;
  void openDocument() override { docRequested_ = true; }
  bool refreshFeed() override;

  std::string appId_;
  tta::Vm vm_;
  tta::HostState host_;
  std::string error_;
  std::unique_ptr<NewsListView> list_;
  std::string listIndex_;  // In/ file of a pending openList; empty = none
  int32_t listSource_ = 0;
  int32_t listRow_ = 0;
  bool docRequested_ = false;
  bool refreshRequested_ = false;
  bool fromDoc_ = false;
  uint32_t heapBefore_ = 0;
  uint16_t permissions_ = 0;
};
