// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <GfxRenderer.h>

#include <cstdint>
#include <string>
#include <vector>

#include "ttl/TtlSyncCore.h"

// The articles list of one source (no tabs): a paged table of contents with read badges. One
// component for the built-in News page and for Teeny Tiny Apps (host API v2 "view_*"), so the two
// can never drift. It owns the data and the focus cursor and draws into a rectangle; the owner
// supplies the files (index path, read list) and the chrome (header, button hints). Not thread
// safe: callers hold the activity's RenderLock around navigation, like any other drawing state.
class DocListView {
 public:
  explicit DocListView(GfxRenderer& renderer) : renderer(renderer) {}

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
  // The shown source's name (the articles list header); empty when there is none.
  const std::string& sourceName() const {
    static const std::string kNone;
    return sourceIndex_ >= 0 && sourceIndex_ < static_cast<int>(sources_.size())
               ? sources_[static_cast<size_t>(sourceIndex_)]
               : kNone;
  }
  int sourceCount() const { return static_cast<int>(sources_.size()); }
  int focusRow() const { return focusRow_; }
  int articleCount() const { return static_cast<int>(articles_.size()); }
  const ttl::TtlDocIndexEntry* focusedEntry() const;  // nullptr when nothing is focused

  void draw(int x, int y, int width, int height);
  // Touch, against the last draw: the source tab or the article row (toc row, as setCursor takes)
  // under (x, y), or -1.
  int tabAt(int x, int y) const;
  int rowAt(int x, int y) const;
  static void drawCenteredMessage(const GfxRenderer& renderer, int x, int y, int width, int height,
                                  const char* message);

 private:
  struct Band {  // one drawn hit span: [from, to) on its axis
    int16_t from;
    int16_t to;
    int16_t index;
  };
  static int bandAt(const std::vector<Band>& bands, int at);

  void rebuildToc();
  void setSourceIndex(int index);
  std::vector<ttl::TtlDocPage> currentPages() const;
  int focusedArticleIndex() const;
  void ensureTocLayout(int textWidth, int sectionH);
  void drawToc(int x, int y, int width, int height);
  void drawPageDots(int x, int y, int width, int height, int pageCount, int activePage);
  void drawBadge(int cx, int cy, int number, bool completed, bool invert);

  GfxRenderer& renderer;
  std::vector<ttl::TtlDocIndexEntry> entries_;
  std::vector<std::string> sources_;
  std::vector<ttl::TtlDocIndexEntry> articles_;
  std::vector<ttl::TtlDocTocRow> toc_;
  // Page split of toc_ from the last draw (row heights need the renderer);
  // pagesSource_ is the source it was computed for (-1 = none yet).
  std::vector<ttl::TtlDocPage> pages_;
  int pagesSource_ = -1;
  // Cached wrapped lines & row heights for toc_ at (layoutSource_, layoutWidth_), avoiding double-wrapping per frame.
  std::vector<std::vector<std::string>> wrappedTitles_;
  std::vector<int> rowHeights_;
  int layoutSource_ = -1;
  int layoutWidth_ = -1;
  std::vector<std::string> read_;
  int sourceIndex_ = 0;
  int focusRow_ = 0;
  // Hit spans from the last draw: tabs along x inside the tab strip, article rows along y.
  std::vector<Band> tabBands_;
  std::vector<Band> rowBands_;
  int16_t tabTop_ = 0;
  int16_t tabBottom_ = 0;
  int16_t left_ = 0;
  int16_t right_ = 0;
};
