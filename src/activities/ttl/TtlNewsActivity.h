// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "activities/Activity.h"
#include "components/NewsListView.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncSession.h"

// Offline Newspaper TOC: a header, a source tab bar, and a full-width article
// list split into discrete pages (page dots under the tabs when a source needs
// more than one). Left/Right (like Up/Down) step articles and wrap within the
// page; long-press Left/Right turns the source's pages, then switches source
// (wrapping from the last source to the first and back). Deliver Now / Settings start a Wi-Fi refresh; this page
// itself has no Refresh control.
class TtlNewsActivity final : public Activity {
 public:
  explicit TtlNewsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ttl::TtlNewsResume resume = {});

  bool preventAutoSleep() override { return busy_; }
  bool skipLoopDelay() override { return busy_; }
  void onEnter() override;
  void onExit() override;
  void onBackButton();
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class Layout { Unpaired, Empty, Ready };

  Layout currentLayout() const;
  void loadIndex(bool sweepRetention = true);
  void navigate(void (NewsListView::*move)(int), int direction);
  void confirm();
  void startRefresh();
  void runRefresh();
  bool wifiConnected() const;
  void openFocusedArticle();

  void drawHeaderBar(int width, int barY, int barH);
  void drawDownloadHeadline(int x, int y, int width, int height);
  // Source logo (1-bit BMP streamed from SD, never PNG/JPG); returns the drawn width, 0 when missing.
  int drawSourceLogo(const std::string& logoId, int x, int y, int size) const;
  void releaseListMemory();
  void drawFooter();

  ttl::TtlNewsResume resume_;
  NewsListView list_;
  bool busy_ = false;
  bool cancelRequested_ = false;
  bool goHomeRequested_ = false;
  bool wifiUsed_ = false;
  bool openReaderOnExit_ = false;
  std::string statusTitle_;
  // Article being downloaded (news refresh): source shown on top, title as a headline.
  std::string statusSource_;
  std::string statusLang_;
  std::string statusLogoId_;
  int statusIndex_ = 0;
  int statusTotal_ = 0;
};
