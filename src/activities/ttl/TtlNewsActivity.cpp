// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "TtlNewsActivity.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"
#include "util/TaskWatchdog.h"

namespace {

constexpr int kBadgeSize = 22;
constexpr int kSourceTabH = 30;
constexpr size_t kIndexCap = 48 * 1024;

int clampIndex(int index, int count) {
  if (count <= 0) return 0;
  if (index < 0) return 0;
  if (index >= count) return count - 1;
  return index;
}

void midCircle(GfxRenderer& renderer, int cx, int cy, int radius, bool fill, bool black) {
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

void drawTick(GfxRenderer& renderer, int cx, int cy, bool black) {
  const int x1 = cx - 5;
  const int y1 = cy;
  const int x2 = cx - 1;
  const int y2 = cy + 5;
  const int x3 = cx + 6;
  const int y3 = cy - 5;
  renderer.drawLine(x1, y1, x2, y2, 2, black);
  renderer.drawLine(x2, y2, x3, y3, 2, black);
}

int firstArticleRow(const std::vector<ttl::TtlNewsTocRow>& toc, int start = 0) {
  for (int i = std::max(0, start); i < static_cast<int>(toc.size()); ++i) {
    if (toc[static_cast<size_t>(i)].kind == ttl::TtlNewsTocKind::Article) return i;
  }
  return 0;
}

}  // namespace

TtlNewsActivity::TtlNewsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ttl::TtlNewsResume resume)
    : Activity("TtlNews", renderer, mappedInput), resume_(std::move(resume)) {}

void TtlNewsActivity::onEnter() {
  loadIndex();
  applyResume();
  Activity::onEnter();
  requestUpdate();
  const bool retry = ttl::ttlConsumeNewsRetry();
  if (resume_.startRefresh || retry) startRefresh();
}

void TtlNewsActivity::onExit() {
  Activity::onExit();
  if (wifiUsed_ && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    if (openReaderOnExit_) {
      silentRestartToReader();
    } else {
      silentRestartToNews();
    }
  }
}

void TtlNewsActivity::onBackButton() { onGoHome(); }

TtlNewsActivity::Layout TtlNewsActivity::currentLayout() const {
  if (!TTL_STORE.hasToken()) return Layout::Unpaired;
  if (entries_.empty()) return Layout::Empty;
  return Layout::Ready;
}

void TtlNewsActivity::loadIndex() {
  ttl::ttlMigrateLegacySystemFiles();
  entries_.clear();
  std::string text;
  if (Storage.exists(ttl::kNewsIndexPath)) {
    if (!Storage.readFileToString("TTL", ttl::kNewsIndexPath, kIndexCap, text)) text.clear();
  }
  if (!text.empty() && !ttl::ttlParseNewsIndex(text, entries_)) entries_.clear();
  ttl::ttlLoadNewsRead(read_);
  read_ = ttl::ttlPruneNewsRead(read_, entries_);
  ttl::ttlSaveNewsRead(read_);
  sources_ = ttl::ttlNewsSources(entries_);
  sourceIndex_ = clampIndex(sourceIndex_, static_cast<int>(sources_.size()));
  rebuildToc();
}

void TtlNewsActivity::rebuildToc() {
  articles_.clear();
  const std::string source = sources_.empty() ? "" : sources_[static_cast<size_t>(sourceIndex_)];
  for (const auto& entry : entries_) {
    if (!source.empty() && entry.source != source) continue;
    articles_.push_back(entry);
  }
  toc_ = ttl::ttlBuildNewsToc(entries_, source);
  focusRow_ = firstArticleRow(toc_);
  tocFirst_ = 0;
}

void TtlNewsActivity::applyResume() {
  if (currentLayout() != Layout::Ready) return;
  if (!resume_.source.empty()) {
    for (size_t i = 0; i < sources_.size(); ++i) {
      if (sources_[i] == resume_.source) {
        sourceIndex_ = static_cast<int>(i);
        break;
      }
    }
    rebuildToc();
  }
  if (!resume_.articleFilename.empty()) {
    for (size_t i = 0; i < toc_.size(); ++i) {
      if (toc_[i].kind == ttl::TtlNewsTocKind::Article && toc_[i].filename == resume_.articleFilename) {
        focusRow_ = static_cast<int>(i);
        break;
      }
    }
  } else if (!resume_.section.empty()) {
    for (size_t i = 0; i < toc_.size(); ++i) {
      if (toc_[i].kind == ttl::TtlNewsTocKind::Article && toc_[i].section == resume_.section) {
        focusRow_ = static_cast<int>(i);
        break;
      }
    }
  }
  if (focusRow_ < 0 || focusRow_ >= static_cast<int>(toc_.size()) ||
      toc_[static_cast<size_t>(focusRow_)].kind != ttl::TtlNewsTocKind::Article) {
    focusRow_ = firstArticleRow(toc_);
  }
}

void TtlNewsActivity::setSourceIndex(const int index) {
  if (sources_.empty()) return;
  const int next = clampIndex(index, static_cast<int>(sources_.size()));
  if (next == sourceIndex_) return;
  sourceIndex_ = next;
  rebuildToc();
}

int TtlNewsActivity::focusedArticleIndex() const {
  if (focusRow_ < 0 || focusRow_ >= static_cast<int>(toc_.size())) return -1;
  const auto& row = toc_[static_cast<size_t>(focusRow_)];
  if (row.kind != ttl::TtlNewsTocKind::Article) return -1;
  return row.articleIndex;
}

int TtlNewsActivity::articleRowHeight(const std::string& title, const int textWidth) const {
  const int font = UI_12_FONT_ID;
  const int lineH = renderer.getLineHeight(font);
  const auto lines = renderer.wrappedText(font, title.c_str(), std::max(8, textWidth), 3);
  const int count = std::max(1, static_cast<int>(lines.size()));
  return count * lineH + 20;
}

void TtlNewsActivity::ensureSelectionVisible(const int viewportHeight, const std::vector<int>& heights) {
  const int count = static_cast<int>(heights.size());
  if (count <= 0 || viewportHeight <= 0) {
    tocFirst_ = 0;
    return;
  }
  if (focusRow_ < 0) focusRow_ = 0;
  if (focusRow_ >= count) focusRow_ = count - 1;
  if (tocFirst_ < 0) tocFirst_ = 0;
  if (tocFirst_ >= count) tocFirst_ = count - 1;

  auto spanFits = [&](int first, int last) {
    if (last < first) return false;
    int used = 0;
    for (int i = first; i <= last; ++i) {
      used += heights[static_cast<size_t>(i)];
      if (used > viewportHeight) return false;
    }
    return true;
  };

  // Keep a section heading immediately above the focused article in view when it fits.
  int target = focusRow_;
  if (target > 0 && toc_[static_cast<size_t>(target)].kind == ttl::TtlNewsTocKind::Article &&
      toc_[static_cast<size_t>(target - 1)].kind == ttl::TtlNewsTocKind::Section) {
    if (spanFits(target - 1, focusRow_)) target = focusRow_ - 1;
  }

  if (focusRow_ < tocFirst_) {
    tocFirst_ = target;
    return;
  }

  if (spanFits(tocFirst_, focusRow_)) return;

  // Scroll just enough that the focused row is fully visible at the bottom.
  int used = heights[static_cast<size_t>(focusRow_)];
  int start = focusRow_;
  while (start > 0 && used + heights[static_cast<size_t>(start - 1)] <= viewportHeight) {
    start -= 1;
    used += heights[static_cast<size_t>(start)];
  }
  tocFirst_ = start;
}

void TtlNewsActivity::stepArticle(const int direction) {
  if (currentLayout() != Layout::Ready || toc_.empty()) return;
  int next = focusRow_ + direction;
  while (next >= 0 && next < static_cast<int>(toc_.size())) {
    if (toc_[static_cast<size_t>(next)].kind == ttl::TtlNewsTocKind::Article) {
      focusRow_ = next;
      return;
    }
    next += direction;
  }
}

void TtlNewsActivity::hopSection(const int direction) {
  if (currentLayout() != Layout::Ready || toc_.empty()) return;
  focusRow_ = ttl::ttlNewsTocSectionHop(toc_, focusRow_, direction);
}

void TtlNewsActivity::confirm() {
  if (currentLayout() != Layout::Ready) return;
  openFocusedArticle();
}

void TtlNewsActivity::loop() {
  if (busy_) {
    mappedInput.update(true);
    if (mappedInput.isPressed(MappedInputManager::Button::Back) ||
        mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      cancelRequested_ = true;
    }
    if (mappedInput.wasHomeGesture()) {
      cancelRequested_ = true;
      goHomeRequested_ = true;
    }
    return;
  }

  if (mappedInput.wasHomeGesture()) {
    onGoHome();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onBackButton();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    confirm();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    setSourceIndex(sourceIndex_ - 1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    setSourceIndex(sourceIndex_ + 1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Up, 500)) {
    hopSection(-1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Down, 500)) {
    hopSection(1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    stepArticle(-1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    stepArticle(1);
    requestUpdate();
    return;
  }
}

void TtlNewsActivity::saveCursor() const {
  ttl::TtlNewsResume cursor;
  if (!sources_.empty() && sourceIndex_ >= 0 && sourceIndex_ < static_cast<int>(sources_.size())) {
    cursor.source = sources_[static_cast<size_t>(sourceIndex_)];
  }
  const int article = focusedArticleIndex();
  if (article >= 0 && article < static_cast<int>(articles_.size())) {
    cursor.section = articles_[static_cast<size_t>(article)].section;
    cursor.articleFilename = articles_[static_cast<size_t>(article)].filename;
  }
  ttl::ttlSaveNewsResume(cursor);
}

void TtlNewsActivity::openFocusedArticle() {
  const int article = focusedArticleIndex();
  if (article < 0 || article >= static_cast<int>(articles_.size())) return;
  const auto& entry = articles_[static_cast<size_t>(article)];
  const std::string path = std::string(ttl::kNewsDirectory) + "/" + entry.filename;
  if (!Storage.exists(path.c_str())) {
    statusTitle_ = "File missing";
    requestUpdate();
    return;
  }
  saveCursor();
  if (wifiUsed_) {
    APP_STATE.openEpubPath = path;
    APP_STATE.saveToFile();
    openReaderOnExit_ = true;
  }
  activityManager.goToReader(path);
}

bool TtlNewsActivity::wifiConnected() const {
  return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

void TtlNewsActivity::startRefresh() {
  if (!TTL_STORE.hasToken()) return;
  wifiUsed_ = true;
  if (wifiConnected()) {
    runRefresh();
    return;
  }
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    statusTitle_ = "Low memory";
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(wifi), [this](const ActivityResult& result) {
    if (result.isCancelled || !wifiConnected()) {
      statusTitle_ = "Wi-Fi needed";
      requestUpdate();
      return;
    }
    runRefresh();
  });
}

void TtlNewsActivity::runRefresh() {
  {
    RenderLock lock(*this);
    busy_ = true;
    cancelRequested_ = false;
    goHomeRequested_ = false;
    statusTitle_ = "Fetching news";
  }
  requestUpdateAndWait();

  TtlSyncCallbacks callbacks;
  callbacks.ctx = this;
  callbacks.cancel = &cancelRequested_;
  callbacks.onStatus = [](const TtlSyncStatus& status, void* ctx) {
    auto* self = static_cast<TtlNewsActivity*>(ctx);
    {
      RenderLock lock(*self);
      self->statusTitle_ = status.title.empty() ? "Fetching news" : status.title;
    }
    self->requestUpdateAndWait();
  };
  callbacks.pump = [](void* ctx) {
    auto* self = static_cast<TtlNewsActivity*>(ctx);
    self->mappedInput.update(true);
    if (self->mappedInput.isPressed(MappedInputManager::Button::Back) ||
        self->mappedInput.wasPressed(MappedInputManager::Button::Back)) {
      self->cancelRequested_ = true;
    }
    if (self->mappedInput.wasHomeGesture()) {
      self->cancelRequested_ = true;
      self->goHomeRequested_ = true;
    }
  };

  const TtlSyncRunResult result = ttlRunNewsSync(callbacks);
  busy_ = false;
  // The pump callback sets goHomeRequested_ on the home gesture.
  // cppcheck-suppress knownConditionTrueFalse
  if (goHomeRequested_) {
    onGoHome(HomeMenuItem::NEWS);
    return;
  }
  loadIndex();
  applyResume();
  statusTitle_ = result.cancelled ? "Stopped" : result.message;
  requestUpdate();
  if (wifiUsed_) silentRestartToNews();
}

void TtlNewsActivity::drawHeaderBar(const int width, const int barY, const int barH) {
  GUI.drawHeader(renderer, Rect{0, barY, width, barH}, "Newspaper");
}

void TtlNewsActivity::drawCenteredMessage(const int x, const int y, const int width, const int height,
                                          const char* message) {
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

void TtlNewsActivity::drawBadge(const int cx, const int cy, const int number, const bool completed, const bool invert) {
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

void TtlNewsActivity::drawSourceTabs(const int x, const int y, const int width, const int height) {
  if (sources_.empty()) return;
  const int font = UI_10_FONT_ID;
  const int pad = 8;
  const int gap = 6;
  const int tabH = std::min(height - 2, renderer.getLineHeight(font) + 10);
  const int tabY = y + std::max(0, (height - tabH) / 2);
  std::vector<int> widths;
  widths.reserve(sources_.size());
  int total = 0;
  for (const auto& source : sources_) {
    const int w = renderer.getTextWidth(font, source.c_str()) + pad * 2;
    widths.push_back(w);
    total += w + gap;
  }
  if (!total) return;
  int origin = x + 8;
  if (total > width - 8 && sourceIndex_ > 0) {
    int before = 0;
    for (int i = 0; i < sourceIndex_; ++i) before += widths[static_cast<size_t>(i)] + gap;
    origin -= std::max(0, before - (width / 4));
  }
  int cx = origin;
  const bool invert = GUI.homeStyleSelectionInvertsText();
  for (int i = 0; i < static_cast<int>(sources_.size()); ++i) {
    const int w = widths[static_cast<size_t>(i)];
    if (cx + w < x || cx > x + width) {
      cx += w + gap;
      continue;
    }
    const bool selected = i == sourceIndex_;
    const int drawW = std::min(w, x + width - cx);
    if (selected) {
      GUI.drawHomeStyleSelection(renderer, Rect{cx, tabY, drawW, tabH});
    } else {
      renderer.drawRect(cx, tabY, drawW, tabH, true);
    }
    const int textH = renderer.getLineHeight(font);
    renderer.drawText(font, cx + pad, tabY + (tabH - textH) / 2, sources_[static_cast<size_t>(i)].c_str(),
                      !(selected && invert));
    cx += w + gap;
  }
}

void TtlNewsActivity::drawToc(const int x, const int y, const int width, const int height) {
  const int titleFont = UI_12_FONT_ID;
  const int headingFont = UI_12_FONT_ID;
  const int textH = renderer.getLineHeight(titleFont);
  const int headingH = renderer.getLineHeight(headingFont);
  const int sectionH = headingH + 16;
  const int textX = x + 12 + kBadgeSize + 10;
  const int textW = std::max(8, x + width - 8 - textX);
  const int count = static_cast<int>(toc_.size());
  if (count <= 0) return;

  std::vector<int> heights(static_cast<size_t>(count));
  for (int i = 0; i < count; ++i) {
    const auto& row = toc_[static_cast<size_t>(i)];
    heights[static_cast<size_t>(i)] =
        row.kind == ttl::TtlNewsTocKind::Section ? sectionH : articleRowHeight(row.label, textW);
  }
  ensureSelectionVisible(height, heights);

  const bool invert = GUI.homeStyleSelectionInvertsText();
  int cy = y;
  for (int i = tocFirst_; i < count; ++i) {
    const int rowH = heights[static_cast<size_t>(i)];
    if (cy + rowH > y + height) break;  // never half-clip the last row
    const auto& row = toc_[static_cast<size_t>(i)];
    if (row.kind == ttl::TtlNewsTocKind::Section) {
      renderer.drawText(headingFont, x + 12, cy + (sectionH - headingH) / 2, row.label.c_str(), true,
                        EpdFontFamily::BOLD);
      cy += rowH;
      continue;
    }
    const bool focused = i == focusRow_;
    if (focused) GUI.drawHomeStyleSelection(renderer, Rect{x, cy, width, rowH});
    const int badgeCx = x + 12 + kBadgeSize / 2;
    const int badgeCy = cy + rowH / 2;
    const bool completed = ttl::ttlNewsIsRead(read_, row.filename);
    drawBadge(badgeCx, badgeCy, row.number, completed, focused && invert);
    const auto lines = renderer.wrappedText(titleFont, row.label.c_str(), textW, 3);
    int ty = cy + 10;
    const bool textBlack = !(focused && invert);
    if (lines.empty()) {
      renderer.drawText(titleFont, textX, ty, row.label.c_str(), textBlack);
    } else {
      for (const auto& line : lines) {
        renderer.drawText(titleFont, textX, ty, line.c_str(), textBlack);
        ty += textH;
      }
    }
    cy += rowH;
  }
}

void TtlNewsActivity::drawFooter() {
  const char* confirm = currentLayout() == Layout::Ready ? "Open" : "";
  const auto labels = mappedInput.mapLabels("Back", confirm, currentLayout() == Layout::Ready ? "Up" : "",
                                            currentLayout() == Layout::Ready ? "Down" : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void TtlNewsActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const int barY = metrics.topPadding;
  const int barH = metrics.headerHeight;
  const int footerH = metrics.buttonHintsHeight;
  const int contentY = barY + barH;
  const int contentH = std::max(1, height - contentY - footerH);

  drawHeaderBar(width, barY, barH);

  if (busy_) {
    const char* message = statusTitle_.empty() ? "Fetching news" : statusTitle_.c_str();
    drawCenteredMessage(0, contentY, width, contentH, message);
  } else if (currentLayout() == Layout::Unpaired) {
    drawCenteredMessage(0, contentY, width, contentH, "Pair in TTL Sync to get news");
  } else if (currentLayout() == Layout::Empty) {
    drawCenteredMessage(0, contentY, width, contentH, "No news yet — use Deliver Now on Home");
  } else {
    const int tabH = kSourceTabH;
    drawSourceTabs(0, contentY, width, tabH);
    drawToc(0, contentY + tabH, width, std::max(1, contentH - tabH));
  }

  drawFooter();
  renderer.displayBuffer();
}
