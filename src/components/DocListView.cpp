// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "components/DocListView.h"

#include <algorithm>
#include <cstdio>

#include "components/PageDots.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlRedesignUi.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr int kBadgeSize = 22;
constexpr int kRowPad = 16;         // above and below an article title (generous, uncrowded rows)
constexpr int kPageDotsX = 9;       // centre line of the left-margin dots
constexpr int kPageDotsInset = 16;  // rows start right of the dots

int clampIndex(int index, int count) {
  if (count <= 0) return 0;
  if (index < 0) return 0;
  if (index >= count) return count - 1;
  return index;
}

void midCircle(const GfxRenderer& renderer, int cx, int cy, int radius, bool fill, bool black) {
  int x = radius;
  int y = 0;
  int err = 0;
  while (x >= y) {
    if (fill) {
      renderer.drawLine(cx - x, cy + y, cx + x, cy + y, black);
      if (y != 0) renderer.drawLine(cx - x, cy - y, cx + x, cy - y, black);
      if (x != y) {
        renderer.drawLine(cx - y, cy + x, cx + y, cy + x, black);
        renderer.drawLine(cx - y, cy - x, cx + y, cy - x, black);
      }
    } else {
      renderer.drawPixel(cx + x, cy + y, black);
      renderer.drawPixel(cx + y, cy + x, black);
      renderer.drawPixel(cx - y, cy + x, black);
      renderer.drawPixel(cx - x, cy + y, black);
      renderer.drawPixel(cx - x, cy - y, black);
      renderer.drawPixel(cx - y, cy - x, black);
      renderer.drawPixel(cx + y, cy - x, black);
      renderer.drawPixel(cx + x, cy - y, black);
    }
    y += 1;
    if (err <= 0) {
      err += 2 * y + 1;
    } else {
      x -= 1;
      err += 2 * (y - x) + 1;
    }
  }
}

void drawTick(const GfxRenderer& renderer, int cx, int cy, bool black) {
  const int x1 = cx - 5;
  const int y1 = cy;
  const int x2 = cx - 1;
  const int y2 = cy + 5;
  const int x3 = cx + 6;
  const int y3 = cy - 5;
  renderer.drawLine(x1, y1, x2, y2, 2, black);
  renderer.drawLine(x2, y2, x3, y3, 2, black);
}

int firstArticleRow(const std::vector<ttl::TtlDocTocRow>& toc, int start = 0) {
  for (int i = std::max(0, start); i < static_cast<int>(toc.size()); ++i) {
    if (toc[static_cast<size_t>(i)].kind == ttl::TtlDocTocKind::Article) return i;
  }
  return 0;
}

}  // namespace

void DocListView::load(const char* indexPath, const std::vector<std::string>& read) {
  entries_.clear();
  // Streamed, bounded and no-throw: a low-memory index read leaves the list empty instead of aborting.
  if (!ttl::ttlLoadDocIndexFile(indexPath, entries_)) entries_.clear();
  read_ = ttl::ttlPruneDocRead(read, entries_);
  sources_ = ttl::ttlDocSources(entries_);
  sourceIndex_ = clampIndex(sourceIndex_, static_cast<int>(sources_.size()));
  rebuildToc();
}

void DocListView::release() {
  std::vector<ttl::TtlDocIndexEntry>().swap(entries_);
  std::vector<ttl::TtlDocIndexEntry>().swap(articles_);
  std::vector<ttl::TtlDocTocRow>().swap(toc_);
  std::vector<ttl::TtlDocPage>().swap(pages_);
  std::vector<std::string>().swap(read_);
  std::vector<Band>().swap(tabBands_);
  std::vector<Band>().swap(rowBands_);
  std::vector<std::vector<std::string>>().swap(wrappedTitles_);
  std::vector<int>().swap(rowHeights_);
  pagesSource_ = -1;
  layoutSource_ = -1;
  layoutWidth_ = -1;
}

void DocListView::applyScriptFont() const {
  // Tamil titles need a Tamil SD family registered as the UI fallback. Swap it in here, before
  // any Wi-Fi/TLS work, so the list and the download screen render Tamil instead of boxes.
  if (!ttl::ttlDocHasTamil(entries_))
    return;  // keep whatever is loaded; the reader restores the saved font for other books
  ttl::ttlApplyScriptFont(renderer, "ta", "");
}

void DocListView::rebuildToc() {
  articles_.clear();
  const std::string source = sources_.empty() ? "" : sources_[static_cast<size_t>(sourceIndex_)];
  for (const auto& entry : entries_) {
    if (!source.empty() && entry.source != source) continue;
    articles_.push_back(entry);
  }
  toc_ = ttl::ttlBuildDocToc(entries_, source);
  pages_.clear();
  pagesSource_ = -1;
  wrappedTitles_.clear();
  rowHeights_.clear();
  layoutSource_ = -1;
  layoutWidth_ = -1;
  focusRow_ = firstArticleRow(toc_);
}

void DocListView::setSourceIndex(const int index) {
  if (sources_.empty()) return;
  const int next = clampIndex(index, static_cast<int>(sources_.size()));
  if (next == sourceIndex_) return;
  sourceIndex_ = next;
  rebuildToc();
}

std::vector<ttl::TtlDocPage> DocListView::currentPages() const {
  // Until the new source has been drawn its split is unknown: one page.
  if (pagesSource_ != sourceIndex_ || pages_.empty()) return {};
  return pages_;
}

int DocListView::focusedArticleIndex() const {
  if (focusRow_ < 0 || focusRow_ >= static_cast<int>(toc_.size())) return -1;
  const auto& row = toc_[static_cast<size_t>(focusRow_)];
  if (row.kind != ttl::TtlDocTocKind::Article) return -1;
  return row.articleIndex;
}

void DocListView::ensureTocLayout(const int textWidth, const int sectionH) {
  const size_t count = toc_.size();
  if (layoutSource_ == sourceIndex_ && layoutWidth_ == textWidth && rowHeights_.size() == count &&
      wrappedTitles_.size() == count) {
    return;
  }
  const int font = UI_12_FONT_ID;
  const int lineH = renderer.getLineHeight(font);
  const int clampedW = std::max(8, textWidth);
  wrappedTitles_.clear();
  wrappedTitles_.resize(count);
  rowHeights_.assign(count, sectionH);
  for (size_t i = 0; i < count; ++i) {
    const auto& row = toc_[i];
    if (row.kind == ttl::TtlDocTocKind::Section) continue;
    std::string titleOnly = row.label;
    const auto sep = titleOnly.find(" \xC2\xB7 ");
    if (sep != std::string::npos) titleOnly.resize(sep);
    wrappedTitles_[i] = renderer.wrappedText(font, titleOnly.c_str(), clampedW, 2);
    const int lines = std::max(1, static_cast<int>(wrappedTitles_[i].size()));
    const bool hasMeta = row.label.find(" \xC2\xB7 ") != std::string::npos;
    rowHeights_[i] = lines * lineH + 2 * kRowPad + (hasMeta ? renderer.getLineHeight(SMALL_FONT_ID) + 2 : 0);
  }
  layoutSource_ = sourceIndex_;
  layoutWidth_ = textWidth;
}

void DocListView::setCursor(const int source, const int row) {
  if (empty()) return;
  setSourceIndex(source);
  const bool isArticle = row >= 0 && row < static_cast<int>(toc_.size()) &&
                         toc_[static_cast<size_t>(row)].kind == ttl::TtlDocTocKind::Article;
  focusRow_ = isArticle ? row : firstArticleRow(toc_);
}

const ttl::TtlDocIndexEntry* DocListView::focusedEntry() const {
  const int article = focusedArticleIndex();
  if (article < 0 || article >= static_cast<int>(articles_.size())) return nullptr;
  return &articles_[static_cast<size_t>(article)];
}

void DocListView::step(const int direction) {
  if (toc_.empty()) return;
  // Circular within the visible page: past the last item wraps to the first.
  focusRow_ = ttl::ttlDocStepArticleInPage(toc_, currentPages(), focusRow_, direction);
}

void DocListView::nextUnread() {
  const auto next = ttl::ttlDocNextUnread(entries_, sources_, read_, sourceIndex_, focusRow_);
  if (next.found) setCursor(next.source, next.row);
}

void DocListView::longStep(const int direction) {
  if (toc_.empty()) return;
  // One source at a time: Left / Right page within this source and stop at its ends.
  const auto own = currentPages();
  const int ownCount = std::max(1, static_cast<int>(own.size()));
  const int ownPage = own.empty() ? 0 : ttl::ttlDocPageForRow(own, focusRow_);
  const int target = std::clamp(ownPage + (direction > 0 ? 1 : -1), 0, ownCount - 1);
  if (target != ownPage) focusRow_ = ttl::ttlDocFirstArticleOnPage(toc_, own, target);
}

void DocListView::hopSection(const int direction) {
  if (toc_.empty()) return;
  focusRow_ = ttl::ttlDocTocSectionHop(toc_, focusRow_, direction);
}

void DocListView::drawCenteredMessage(const GfxRenderer& renderer, const int x, const int y, const int width,
                                      const int height, const char* message) {
  const int font = UI_12_FONT_ID;
  const auto lines = renderer.wrappedText(font, message, std::max(1, width - 24), 4);
  const int lineH = renderer.getLineHeight(font);
  const int blockH = static_cast<int>(lines.size()) * lineH;
  int cy = y + std::max(0, (height - blockH) / 2);
  for (const auto& line : lines) {
    const int lineW = renderer.getTextWidth(font, line.c_str());
    renderer.drawText(font, x + (width - lineW) / 2, cy + lineH - 4, line.c_str());
    cy += lineH;
  }
}

void DocListView::drawBadge(const int cx, const int cy, const int number, const bool completed, const bool invert) {
  const int radius = kBadgeSize / 2;
  const bool ink = !invert;
  if (completed) {
    midCircle(renderer, cx, cy, radius, true, ink);
    drawTick(renderer, cx, cy, !ink);
    return;
  }
  midCircle(renderer, cx, cy, radius, false, ink);
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%d", number);
  const int font = UI_10_FONT_ID;
  const int textW = renderer.getTextWidth(font, buf);
  const int textH = renderer.getLineHeight(font);
  renderer.drawText(font, cx - textW / 2, cy - textH / 2, buf, ink);
}

void DocListView::drawToc(const int x, const int y, const int width, const int height) {
  const int titleFont = UI_12_FONT_ID;
  const int headingFont = UI_12_FONT_ID;
  const int textH = renderer.getLineHeight(titleFont);
  const int headingH = renderer.getLineHeight(headingFont);
  const int sectionH = headingH + 16;
  int textW = std::max(8, x + width - 8 - (x + 12 + kBadgeSize + 10));
  const int count = static_cast<int>(toc_.size());
  if (count <= 0) return;

  ensureTocLayout(textW, sectionH);
  if (focusRow_ < 0) focusRow_ = 0;
  if (focusRow_ >= count) focusRow_ = count - 1;

  // Discrete pages. When a source needs more than one, a dot row under the
  // tabs shows the page count and the active page, and costs the list some height.
  // 0.20.3: several pages -> vertical page dots in the left margin (shared helper), rows shifted right past them.
  auto pages = ttl::ttlPaginateDocRows(toc_, rowHeights_, height);
  const int listY = y;
  const int listH = height;
  const bool dotted = pages.size() > 1;
  const int shift = dotted ? kPageDotsInset : 0;
  if (dotted) {
    ensureTocLayout(std::max(8, textW - shift), sectionH);  // wrap titles to the narrower rows
    pages = ttl::ttlPaginateDocRows(toc_, rowHeights_, height);
  }
  const int page = ttl::ttlDocPageForRow(pages, focusRow_);
  pages_ = pages;
  pagesSource_ = sourceIndex_;
  textW = std::max(8, textW - shift);
  if (dotted) {
    drawPageDots(renderer, kPageDotsX, y + height / 2, height - 16, static_cast<int>(pages.size()), page);
    left_ = static_cast<int16_t>(x + shift);
  }
  if (pages.empty()) return;

  const bool invert = GUI.homeStyleSelectionInvertsText();
  const int rowX = x + shift;
  const int textX = rowX + 12 + kBadgeSize + 10;
  const int rowW = width - shift;
  int cy = listY;
  const int firstRow = pages[static_cast<size_t>(page)].first;
  const int lastRow = firstRow + pages[static_cast<size_t>(page)].count;
  for (int i = firstRow; i < lastRow; ++i) {
    const int rowH = rowHeights_[static_cast<size_t>(i)];
    if (cy + rowH > listY + listH && i > firstRow) break;  // never half-clip a row
    const auto& row = toc_[static_cast<size_t>(i)];
    if (row.kind == ttl::TtlDocTocKind::Section) {
      renderer.drawText(headingFont, rowX + 12, cy + (sectionH - headingH) / 2, row.label.c_str(), true,
                        EpdFontFamily::BOLD);
      cy += rowH;
      continue;
    }
    const bool focused = i == focusRow_;
    rowBands_.push_back(Band{static_cast<int16_t>(cy), static_cast<int16_t>(cy + rowH), static_cast<int16_t>(i)});
    if (focused) GUI.drawHomeStyleSelection(renderer, Rect{rowX, cy, rowW, rowH});
    const int badgeCx = rowX + 12 + kBadgeSize / 2;
    const int badgeCy = cy + rowH / 2;
    const bool completed = ttl::ttlDocIsRead(read_, row.filename);
    drawBadge(badgeCx, badgeCy, row.number, completed, focused && invert);
    const auto& lines = wrappedTitles_[static_cast<size_t>(i)];
    const int lineCount = std::max(1, static_cast<int>(lines.size()));
    int ty = cy + (rowH - lineCount * textH) / 2;
    const bool textBlack = !(focused && invert);
    const bool muted = completed && !focused;
    auto put = [&](const char* text) {
      renderer.drawText(titleFont, textX, ty, text, textBlack);
      if (muted) {  // read: grey (every other pixel cleared)
        const int w = renderer.getTextWidth(titleFont, text);
        for (int r = 0; r < textH; ++r) {
          for (int c = (r & 1); c < w; c += 2) renderer.drawPixel(textX + c, ty + r, false);
        }
      }
    };
    if (lines.empty()) {
      put(row.label.c_str());
      ty += textH;
    } else {
      for (const auto& line : lines) {
        put(line.c_str());
        ty += textH;
      }
    }
    const auto sep = row.label.find(" \xC2\xB7 ");
    if (sep != std::string::npos) {
      std::string meta = row.label.substr(sep + 4);
      const auto sep2 = meta.find(" \xC2\xB7 ");
      if (sep2 != std::string::npos) {
        const std::string rest = meta.substr(sep2 + 4);
        meta.resize(sep2);
        if (!rest.empty() && rest != meta) meta += "  " + rest;
      }
      const int metaFont = ttl::ui::hasTamil(meta.c_str()) ? UI_10_FONT_ID : SMALL_FONT_ID;
      const std::string shown = renderer.truncatedText(metaFont, meta.c_str(), rowW - (textX - rowX) - 8);
      renderer.drawText(metaFont, textX, ty, shown.c_str(), textBlack);
    }
    if (i + 1 < lastRow) {
      for (int dx = rowX + 12; dx < rowX + rowW - 12; dx += 2) renderer.drawPixel(dx, cy + rowH - 1, true);
    }
    cy += rowH;
  }
}

void DocListView::draw(const int x, const int y, const int width, const int height) {
  tabBands_.clear();
  rowBands_.clear();
  if (empty()) return;
  left_ = static_cast<int16_t>(x);
  right_ = static_cast<int16_t>(x + width);
  tabTop_ = tabBottom_ = static_cast<int16_t>(y);  // no source tabs: one source at a time
  drawToc(x, y, width, std::max(1, height));
}

int DocListView::bandAt(const std::vector<Band>& bands, const int at) {
  const auto it =
      std::find_if(bands.begin(), bands.end(), [at](const Band& band) { return at >= band.from && at < band.to; });
  return it == bands.end() ? -1 : it->index;
}

int DocListView::tabAt(const int x, const int y) const {
  return y >= tabTop_ && y < tabBottom_ ? bandAt(tabBands_, x) : -1;
}

int DocListView::rowAt(const int x, const int y) const { return x >= left_ && x < right_ ? bandAt(rowBands_, y) : -1; }
