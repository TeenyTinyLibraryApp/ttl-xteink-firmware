// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <GfxRenderer.h>

#include <string>
#include <vector>

#include "ttl/TtlSyncCore.h"

// The Newspaper list: a source tab bar over a paged table of contents with read badges. One
// component for the built-in News page and for Teeny Tiny Apps (host API v2 "view_*"), so the two
// can never drift. It owns the data and the focus cursor and draws into a rectangle; the owner
// supplies the files (index path, read list) and the chrome (header, button hints). Not thread
// safe: callers hold the activity's RenderLock around navigation, like any other drawing state.
class NewsListView {
 public:
  explicit NewsListView(GfxRenderer& renderer) : renderer(renderer) {}

  // Streams the TSV index (bounded, no-throw; unreadable = empty) and prunes `read` to articles
  // still in it. The cursor lands on the first article of the first source.
  void load(const char* indexPath, const std::vector<std::string>& read);
  void release();  // frees the list (the download screen needs none of it)

  bool empty() const { return entries_.empty(); }
  const std::vector<std::string>& readList() const { return read_; }

  // Tamil titles need a Tamil SD family registered as the UI fallback; call once after load(),
  // with the RenderLock held (it swaps the renderer's fallback font).
  void applyScriptFont() const;
  // Restores a (source, row) cursor by number; out-of-range values clamp to the first article.
  void setCursor(int source, int row);

  void step(int direction);        // circular within the visible page
  void longStep(int direction);    // pages of this source, then the next source
  void hopSection(int direction);  // jump to the next/previous section heading
  void nextUnread();               // next unread article in list order (any source, wraps); stays when all are read

  int sourceIndex() const { return sourceIndex_; }
  int sourceCount() const { return static_cast<int>(sources_.size()); }
  int focusRow() const { return focusRow_; }
  int articleCount() const { return static_cast<int>(articles_.size()); }
  const ttl::TtlNewsIndexEntry* focusedEntry() const;  // nullptr when nothing is focused

  void draw(int x, int y, int width, int height);
  static void drawCenteredMessage(const GfxRenderer& renderer, int x, int y, int width, int height,
                                  const char* message);

 private:
  void rebuildToc();
  void setSourceIndex(int index);
  std::vector<ttl::TtlNewsPage> currentPages() const;
  int focusedArticleIndex() const;
  int articleRowHeight(const std::string& title, int textWidth) const;
  void drawSourceTabs(int x, int y, int width, int height);
  void drawToc(int x, int y, int width, int height);
  void drawPageDots(int x, int y, int width, int height, int pageCount, int activePage);
  void drawBadge(int cx, int cy, int number, bool completed, bool invert);

  GfxRenderer& renderer;
  std::vector<ttl::TtlNewsIndexEntry> entries_;
  std::vector<std::string> sources_;
  std::vector<ttl::TtlNewsIndexEntry> articles_;
  std::vector<ttl::TtlNewsTocRow> toc_;
  // Page split of toc_ from the last draw (row heights need the renderer);
  // pagesSource_ is the source it was computed for (-1 = none yet).
  std::vector<ttl::TtlNewsPage> pages_;
  int pagesSource_ = -1;
  std::vector<std::string> read_;
  int sourceIndex_ = 0;
  int focusRow_ = 0;
};
