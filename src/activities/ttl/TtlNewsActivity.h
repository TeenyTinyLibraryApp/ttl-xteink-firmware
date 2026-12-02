// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "activities/Activity.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncSession.h"

// Offline Newspaper TOC: a header, a source tab bar, and a full-width article
// list. Deliver Now / Settings start a Wi-Fi refresh; this page itself has no
// Refresh control.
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
  void loadIndex();
  void applyResume();
  void rebuildToc();
  void setSourceIndex(int index);
  void stepArticle(int direction);
  void hopSection(int direction);
  void confirm();
  void startRefresh();
  void runRefresh();
  bool wifiConnected() const;
  void openFocusedArticle();
  void saveCursor() const;
  void ensureSelectionVisible(int viewportHeight, const std::vector<int>& heights);
  int articleRowHeight(const std::string& title, int textWidth) const;
  int focusedArticleIndex() const;

  void drawHeaderBar(int width, int barY, int barH);
  void drawSourceTabs(int x, int y, int width, int height);
  void drawToc(int x, int y, int width, int height);
  void drawCenteredMessage(int x, int y, int width, int height, const char* message);
  void drawFooter();
  void drawBadge(int cx, int cy, int number, bool completed, bool invert);

  ttl::TtlNewsResume resume_;
  std::vector<ttl::TtlNewsIndexEntry> entries_;
  std::vector<std::string> sources_;
  std::vector<ttl::TtlNewsIndexEntry> articles_;
  std::vector<ttl::TtlNewsTocRow> toc_;
  std::vector<std::string> read_;
  int sourceIndex_ = 0;
  int focusRow_ = 0;
  int tocFirst_ = 0;
  bool busy_ = false;
  bool cancelRequested_ = false;
  bool goHomeRequested_ = false;
  bool wifiUsed_ = false;
  bool openReaderOnExit_ = false;
  std::string statusTitle_;
};
