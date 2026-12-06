// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "TtlNewsActivity.h"

#include <Arduino.h>
#include <Bitmap.h>
#include <FontCacheManager.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <iterator>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"
#include "util/TaskWatchdog.h"

namespace {

constexpr int kBadgeSize = 22;
constexpr int kSourceTabH = 30;
constexpr unsigned long kSourceHoldMs = 500;
constexpr int kPageDotsH = 18;
constexpr int kPageDotRadius = 4;
constexpr int kPageDotPitch = 16;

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
  applyNewsScriptFont();
  applyResume();
  Activity::onEnter();
  requestUpdate();
  const bool retry = ttl::ttlConsumeNewsRetry();
  // A refresh the user started gets a fresh set of automatic low-memory resumes.
  if (resume_.startRefresh && !retry) ttl::ttlResetNewsRetry();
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

void TtlNewsActivity::applyNewsScriptFont() {
  // Tamil titles need a Tamil SD family registered as the UI fallback. Swap it in here, before
  // any Wi-Fi/TLS work, so the list and the download screen render Tamil instead of boxes.
  const bool tamil = std::any_of(entries_.begin(), entries_.end(), [](const ttl::TtlNewsIndexEntry& entry) {
    return ttl::ttlNeedsTamilFont(entry.lang, entry.title) || ttl::ttlHasTamilScript(entry.source);
  });
  if (!tamil) return;  // keep whatever is loaded; the reader restores the saved font for other books
  RenderLock lock;
  ttl::ttlApplyScriptFont(renderer, "ta", "");
}

void TtlNewsActivity::onBackButton() { onGoHome(); }

TtlNewsActivity::Layout TtlNewsActivity::currentLayout() const {
  if (!TTL_STORE.hasToken()) return Layout::Unpaired;
  if (entries_.empty()) return Layout::Empty;
  return Layout::Ready;
}

void TtlNewsActivity::loadIndex(const bool sweepRetention) {
  ttl::ttlMigrateLegacySystemFiles();
  // Drop articles older than "Keep news on device" (no-op without a valid clock). A refresh
  // already swept, so it reloads without a second pass over the index.
  if (sweepRetention) ttl::ttlSweepNewsRetention(SETTINGS.ttlNewsKeepDays, false);
  entries_.clear();
  // Streamed, bounded and no-throw: a low-memory index read leaves the list empty instead of aborting.
  if (!ttl::ttlLoadNewsIndex(entries_)) entries_.clear();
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
  pages_.clear();
  pagesSource_ = -1;
  focusRow_ = firstArticleRow(toc_);
}

void TtlNewsActivity::applyResume() {
  if (currentLayout() != Layout::Ready) return;
  if (!resume_.source.empty()) {
    const auto source = std::find_if(sources_.begin(), sources_.end(),
                                     [this](const std::string& name) { return name == resume_.source; });
    if (source != sources_.end()) sourceIndex_ = static_cast<int>(source - sources_.begin());
    rebuildToc();
  }
  if (!resume_.articleFilename.empty()) {
    const auto article = std::find_if(toc_.begin(), toc_.end(), [this](const ttl::TtlNewsTocRow& row) {
      return row.kind == ttl::TtlNewsTocKind::Article && row.filename == resume_.articleFilename;
    });
    if (article != toc_.end()) focusRow_ = static_cast<int>(article - toc_.begin());
  } else if (!resume_.section.empty()) {
    const auto section = std::find_if(toc_.begin(), toc_.end(), [this](const ttl::TtlNewsTocRow& row) {
      return row.kind == ttl::TtlNewsTocKind::Article && row.section == resume_.section;
    });
    if (section != toc_.end()) focusRow_ = static_cast<int>(section - toc_.begin());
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

std::vector<ttl::TtlNewsPage> TtlNewsActivity::currentPages() const {
  // Until the new source has been drawn its split is unknown: one page.
  if (pagesSource_ != sourceIndex_ || pages_.empty()) return {};
  return pages_;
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

void TtlNewsActivity::stepArticle(const int direction) {
  if (currentLayout() != Layout::Ready || toc_.empty()) return;
  RenderLock lock(*this);
  // Circular within the visible page: past the last item wraps to the first.
  focusRow_ = ttl::ttlNewsStepArticleInPage(toc_, currentPages(), focusRow_, direction);
}

void TtlNewsActivity::longStep(const int direction) {
  if (currentLayout() != Layout::Ready || sources_.empty()) return;
  RenderLock lock(*this);
  const auto pages = currentPages();
  const int pageCount = std::max(1, static_cast<int>(pages.size()));
  const int page = pages.empty() ? 0 : ttl::ttlNewsPageForRow(pages, focusRow_);
  const auto target = ttl::ttlNewsLongStep(sourceIndex_, static_cast<int>(sources_.size()), page, pageCount, direction);
  if (target.source != sourceIndex_) {
    setSourceIndex(target.source);  // lands on the new source's first article (page 0)
    return;
  }
  if (target.page != page) {
    focusRow_ = ttl::ttlNewsFirstArticleOnPage(toc_, pages, target.page);
  } else {
    focusRow_ = firstArticleRow(toc_);  // single source, single page: back to the top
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
  // Long-press Left/Right turns this source's pages, then switches source
  // (circular). wasLongPressed() swallows the release that follows, so a long
  // press never also fires the short-press article step below.
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Left, kSourceHoldMs)) {
    longStep(-1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Right, kSourceHoldMs)) {
    longStep(1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    stepArticle(-1);
    requestUpdate();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    stepArticle(1);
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

void TtlNewsActivity::releaseListMemory() {
  // The download screen needs none of the list; loadIndex() rebuilds it after the run.
  std::vector<ttl::TtlNewsIndexEntry>().swap(entries_);
  std::vector<ttl::TtlNewsIndexEntry>().swap(articles_);
  std::vector<ttl::TtlNewsTocRow>().swap(toc_);
  std::vector<ttl::TtlNewsPage>().swap(pages_);
  std::vector<std::string>().swap(read_);
  pagesSource_ = -1;
}

void TtlNewsActivity::runRefresh() {
  {
    RenderLock lock(*this);
    releaseListMemory();
    busy_ = true;
    cancelRequested_ = false;
    goHomeRequested_ = false;
    statusTitle_ = "Fetching news";
    statusSource_.clear();
    statusLang_.clear();
    statusLogoId_.clear();
    statusIndex_ = 0;
    statusTotal_ = 0;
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
      self->statusSource_ = status.source;
      self->statusLang_ = status.lang;
      self->statusLogoId_ = status.logoId;
      self->statusIndex_ = status.index;
      self->statusTotal_ = status.total;
    }
    self->requestUpdateAndWait();
  };
  callbacks.releaseMemory = [](void* ctx) {
    auto* self = static_cast<TtlNewsActivity*>(ctx);
    RenderLock lock(*self);
    self->releaseListMemory();
    if (auto* fcm = self->renderer.getFontCacheManager()) fcm->releaseSdFontCaches();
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

  std::string message;
  bool cancelled = false;
  {
    // Keep only the summary: the per-article result list (up to ~80 titles) must be freed
    // before the index is reloaded, or the two together can exhaust the heap (v0.4.8 crash).
    TtlSyncRunResult result = ttlRunNewsSync(callbacks);
    message = std::move(result.message);
    cancelled = result.cancelled;
  }
  busy_ = false;
  statusSource_.clear();
  statusLang_.clear();
  statusLogoId_.clear();
  // The pump callback sets goHomeRequested_ on the home gesture.
  // cppcheck-suppress knownConditionTrueFalse
  if (goHomeRequested_) {
    onGoHome(HomeMenuItem::NEWS);
    return;
  }
  loadIndex(/*sweepRetention=*/false);  // the sync already ran retention
  applyResume();
  statusTitle_ = cancelled ? "Stopped" : message;
  requestUpdate();
  if (wifiUsed_) silentRestartToNews();
}

void TtlNewsActivity::drawHeaderBar(const int width, const int barY, const int barH) {
  // While articles download, the "x / y" counter sits in the top bar beside the page title.
  char count[24] = "";
  if (busy_ && !statusSource_.empty() && statusTotal_ > 0) {
    std::snprintf(count, sizeof(count), "%d / %d", statusIndex_, statusTotal_);
  }
  GUI.drawHeader(renderer, Rect{0, barY, width, barH}, "Newspaper", count[0] ? count : nullptr);
}

int TtlNewsActivity::drawSourceLogo(const std::string& logoId, const int x, const int y, const int size) const {
  if (!ttl::ttlIsSafeNewsLogoId(logoId)) return 0;
  const std::string path = ttl::ttlNewsLogoPath(logoId);
  if (!Storage.exists(path.c_str())) return 0;
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return 0;
  int drawn = 0;
  {
    Bitmap bitmap(file);
    if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() <= ttl::kNewsLogoSize * 2 &&
        bitmap.getHeight() <= ttl::kNewsLogoSize * 2 && renderer.drawBitmap(bitmap, x, y, size, size)) {
      drawn = size;
    }
  }
  file.close();
  return drawn;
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

void TtlNewsActivity::drawDownloadHeadline(const int x, const int y, const int width, const int height) {
  const int margin = 20;
  const int textW = std::max(1, width - margin * 2);
  int cy = y + 16;

  // Source on top ("BBC Tamil", "Ars Technica"), led by its logo when one is on the card.
  const int sourceFont = UI_12_FONT_ID;
  const int sourceH = renderer.getLineHeight(sourceFont);
  const int logoSize = ttl::kNewsLogoSize;
  const int rowH = std::max(sourceH, logoSize);
  const int logoW = drawSourceLogo(statusLogoId_, x + margin, cy + (rowH - logoSize) / 2, logoSize);
  const int nameX = x + margin + (logoW > 0 ? logoW + 10 : 0);
  const auto sourceLines = renderer.wrappedText(sourceFont, statusSource_.c_str(),
                                                std::max(1, x + width - margin - nameX), 1, EpdFontFamily::BOLD);
  if (!sourceLines.empty()) {
    renderer.drawText(sourceFont, nameX, cy + (rowH - sourceH) / 2, sourceLines.front().c_str(), true,
                      EpdFontFamily::BOLD);
  }
  cy += rowH + 8;

  // Headline, centred both ways in the space left. Short titles get a bigger face, long ones step
  // down, never below the old UI_12. Tamil only has its SD fallback at the UI sizes, so it stays
  // on UI_12 (no boxes).
  const int bottom = y + height - 8;
  const int areaH = std::max(1, bottom - cy);
  const bool tamil = ttl::ttlNeedsTamilFont(statusLang_, statusTitle_);
  static constexpr int kHeadlineFonts[] = {NOTOSANS_18_FONT_ID, NOTOSANS_16_FONT_ID, NOTOSANS_14_FONT_ID,
                                           UI_12_FONT_ID};
  const int last = static_cast<int>(std::size(kHeadlineFonts)) - 1;
  int tier = tamil ? last : ttl::ttlHeadlineTier(statusTitle_);
  const auto style = tamil ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD;
  for (;; ++tier) {
    const int font = kHeadlineFonts[tier];
    const int lineH = renderer.getLineHeight(font);
    const int maxLines = std::max(1, areaH / std::max(1, lineH));
    const auto lines =
        renderer.wrappedText(font, statusTitle_.c_str(), textW, tier == last ? maxLines : maxLines + 1, style);
    if (tier<last&& static_cast<int>(lines.size())> maxLines) continue;  // would overflow: step down
    const int blockH = static_cast<int>(lines.size()) * lineH;
    int ly = cy + std::max(0, (areaH - blockH) / 2);
    for (const auto& line : lines) {
      const int lineW = std::min(textW, renderer.getTextWidth(font, line.c_str(), style));
      renderer.drawText(font, x + margin + (textW - lineW) / 2, ly, line.c_str(), true, style);
      ly += lineH;
    }
    break;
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
  if (focusRow_ < 0) focusRow_ = 0;
  if (focusRow_ >= count) focusRow_ = count - 1;

  // Discrete pages. When a source needs more than one, a dot row under the
  // tabs shows the page count and the active page, and costs the list some height.
  auto pages = ttl::ttlPaginateNewsRows(toc_, heights, height);
  int listY = y;
  int listH = height;
  if (pages.size() > 1) pages = ttl::ttlPaginateNewsRows(toc_, heights, std::max(1, height - kPageDotsH));
  const int page = ttl::ttlNewsPageForRow(pages, focusRow_);
  pages_ = pages;
  pagesSource_ = sourceIndex_;
  if (pages.size() > 1) {
    drawPageDots(x, y, width, kPageDotsH, static_cast<int>(pages.size()), page);
    listY += kPageDotsH;
    listH -= kPageDotsH;
  }
  if (pages.empty()) return;

  const bool invert = GUI.homeStyleSelectionInvertsText();
  int cy = listY;
  const int firstRow = pages[static_cast<size_t>(page)].first;
  const int lastRow = firstRow + pages[static_cast<size_t>(page)].count;
  for (int i = firstRow; i < lastRow; ++i) {
    const int rowH = heights[static_cast<size_t>(i)];
    if (cy + rowH > listY + listH && i > firstRow) break;  // never half-clip a row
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

void TtlNewsActivity::drawPageDots(const int x, const int y, const int width, const int height, const int pageCount,
                                   const int activePage) {
  if (pageCount <= 1) return;
  const int pitch = std::max(2 * kPageDotRadius + 2, std::min(kPageDotPitch, (width - 24) / pageCount));
  const int total = pitch * (pageCount - 1);
  const int cy = y + height / 2;
  int cx = x + (width - total) / 2;
  for (int i = 0; i < pageCount; ++i) {
    if (i == activePage) {
      midCircle(renderer, cx, cy, kPageDotRadius, true, true);  // filled = this page
    } else {
      midCircle(renderer, cx, cy, kPageDotRadius, false, true);  // hollow = other pages
    }
    cx += pitch;
  }
}

void TtlNewsActivity::drawFooter() {
  const char* confirmed = currentLayout() == Layout::Ready ? "Open" : "";
  const auto labels = mappedInput.mapLabels("Back", confirmed, currentLayout() == Layout::Ready ? "Up" : "",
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

  if (busy_ && !statusSource_.empty()) {
    drawDownloadHeadline(0, contentY, width, contentH);
  } else if (busy_) {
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
