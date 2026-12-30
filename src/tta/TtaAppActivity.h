// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "activities/Activity.h"
#include "components/DocListView.h"
#include "components/themes/BaseTheme.h"
#include "tta/TtaHost.h"
#include "tta/TtaTouchNav.h"
#include "tta/TtaView.h"
#include "tta/TtaVm.h"

struct ThemeMetrics;

// Runs one installed Teeny Tiny App (opened from the Apps list). Lifecycle: load (manifest, memory
// cap, module), run on the main loop (button -> tta_on_button, then tta_on_draw records a display
// list; render() replays it; each call has a watchdog deadline), unload (tta_on_exit, values saved,
// VM freed). Back always leaves, so a broken app cannot trap the user; a trap stops only the app.
//
// Host API v2: also the app's list view (tta::ListView). The article list lives here, in a
// DocListView, not in the app: open/doc requests are recorded during a wasm call and served
// right after it returns, so SD reads and text wrap never count against the call budget.
// Back (at the app's top) goes Home, onto Home 2's Apps row.
class TtaAppActivity final : public Activity, private tta::ListView {
 public:
  TtaAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string appId)
      : Activity("TtaApp", renderer, mappedInput), appId_(std::move(appId)) {}

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  bool start();
  void stop(const char* reason);
  // One input frame: the touch step (focus / cursor seek) if any, the button, then the app's draw.
  void runFrame(int32_t button, int32_t kind, const tta::TouchStep* touch = nullptr);
  // The button into the app (rows focus moved first), then any list request; false = the app stopped.
  bool press(int32_t button, int32_t kind);
  // Touch on the firmware-drawn surfaces (tta/TtaTouchNav.h); true when the gesture was consumed.
  bool handleTouch();
  tta::Gesture readGesture(int& x, int& y) const;
  tta::Surface shownSurface() const;
  // Row or tab under (x, y) on the shown surface, as last drawn (render lock held).
  void locate(tta::Surface surface, int x, int y, tta::HitKind& hit, int& index) const;
  bool changes(const tta::TouchStep& step) const;
  struct RowsWindow {
    Rect area;
    int visible;
    int first;
  };
  RowsWindow rowsWindow(const ThemeMetrics& metrics, int width) const;
  // Loads the requested list (render lock held). nullptr, or a short reason that stops the app.
  const char* serveListRequest();
  void showDocument();
  void drawRows(const ThemeMetrics& metrics, int width) const;
  // Feed apps (News, Blogs): the sources Home with "Sync now" at the bottom, and Back to Home's News / Blogs page.
  bool feedHome() const;
  void moveFeedFocus(int step);
  int feedPageRows() const;
  int feedSyncRow() const;
  bool backToHomeFeed();
  Rect feedSyncRect(const ThemeMetrics& metrics, int width) const;
  void drawFeedHome(const ThemeMetrics& metrics, int width) const;
  int feedRowAt(const ThemeMetrics& metrics, int width, int x, int y) const;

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
  std::unique_ptr<DocListView> list_;
  std::string listIndex_;  // In/ file of a pending openList; empty = none
  int32_t listSource_ = 0;
  int32_t listRow_ = 0;
  bool docRequested_ = false;
  bool refreshRequested_ = false;
  uint32_t heapBefore_ = 0;
  uint16_t permissions_ = 0;
};
