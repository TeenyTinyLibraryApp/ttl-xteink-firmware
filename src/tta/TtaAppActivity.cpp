// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaAppActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string_view>

#include "activities/ActivityManager.h"
#include "components/BigText.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaDocs.h"
#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr unsigned long kLongPressMs = 500;  // same hold as the built-in lists
constexpr uint32_t kSaveIdleMs = 2000;       // one SD write per burst of taps
constexpr uint32_t kHeapReserveBytes = 24 * 1024;

uint32_t clockMs() { return millis(); }

void syncLog(const char* format, ...) __attribute__((format(printf, 1, 2)));
void syncLog(const char* format, ...) {
  char line[128];
  va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  LOG_INF("TTA", "%s", line);
  ttlAppendSyncLog(line);
}

int32_t buttonId(const MappedInputManager& input) {
  using Button = MappedInputManager::Button;
  constexpr Button kButtons[] = {Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down};
  for (size_t i = 0; i < std::size(kButtons); ++i) {
    if (input.wasReleased(kButtons[i])) return static_cast<int32_t>(i + 1);  // ttl.h TTL_BTN_*
  }
  return 0;
}

}  // namespace

void TtaAppActivity::onEnter() {
  Activity::onEnter();
  heapBefore_ = ESP.getFreeHeap();
  if (start()) runFrame(0, 0);
  requestUpdate();
}

bool TtaAppActivity::start() {
  tta::Manifest manifest;
  std::unique_ptr<uint8_t[]> code;
  uint32_t size = 0;
  if (const char* error = tta::loadApp(appId_, manifest, code, size)) {
    stop(error);
    return false;
  }
  const uint32_t need = size + manifest.limits.linearBytes + manifest.limits.stackBytes + tta::kVmOverheadBytes;
  if (need > tta::kMaxVmBytes || ESP.getFreeHeap() < need + kHeapReserveBytes ||
      !ttl::ttlHeapHasRoom(manifest.limits.linearBytes + 1024)) {
    stop("not enough memory");
    return false;
  }
  Storage.mkdir(tta::appPath(appId_, "Out").c_str());
  tta::engine::settle();  // counters current before the app reads them
  host_.appId = appId_;
  host_.view = this;
  host_.statePath = tta::appPath(appId_, "Out", "state.json");
  host_.width = static_cast<int16_t>(renderer.getScreenWidth());
  host_.height = static_cast<int16_t>(renderer.getScreenHeight());
  permissions_ = manifest.permissions;
  manifest.limits.callBudgetMs = tta::kCallBudgetMs;
  tta::Vm::setClock(clockMs);

  size_t importCount = 0;
  const tta::HostImport* imports = tta::hostImports(importCount);
  if (!vm_.load(std::move(code), size, manifest.limits, imports, importCount, permissions_, &host_) ||
      !vm_.call(tta::Export::Init)) {
    stop(vm_.error());
    return false;
  }
  syncLog("tta %s %s start wasm=%u mem=%u free=%u", appId_.c_str(), manifest.version.c_str(),
          static_cast<unsigned>(size), static_cast<unsigned>(vm_.memorySize()),
          static_cast<unsigned>(ESP.getFreeHeap()));
  return true;
}

void TtaAppActivity::stop(const char* reason) {
  error_ = reason ? reason : "stopped";
  syncLog("tta %s stopped: %s", appId_.c_str(), error_.c_str());
  vm_.reset();
}

void TtaAppActivity::runFrame(const int32_t button, const int32_t kind) {
  bool openDoc = false;
  bool refresh = false;
  {
    RenderLock lock(*this);  // the render task reads host_.list, list_ and error_
    // Rows view: Up/Left and Down/Right move the focus before the app hears the button.
    if (host_.rows && button >= 2 && button <= 5) host_.rows->move(button == 2 || button == 4 ? -1 : 1);
    bool ok = button == 0 || vm_.call(tta::Export::Button, button, kind);
    if (ok) {
      if (const char* reason = serveListRequest()) {
        stop(reason);
        ok = false;
      }
    }
    ok = ok && vm_.call(tta::Export::Draw);
    if (!ok && error_.empty()) stop(vm_.error());
    openDoc = ok && docRequested_;
    refresh = ok && refreshRequested_;
    docRequested_ = false;
    refreshRequested_ = false;
  }
  if (refresh) {
    activityManager.goToNewsDelivery();  // after the run the device restarts into this app
    return;
  }
  requestUpdate();
  if (openDoc) showDocument();
}

bool TtaAppActivity::refreshFeed() {
  if (appId_ != tta::kNewsAppId) return false;
  refreshRequested_ = true;
  return true;
}

void TtaAppActivity::openList(const std::string_view index, const int32_t source, const int32_t row) {
  listIndex_.assign(index);
  listSource_ = source;
  listRow_ = row;
}

void TtaAppActivity::navigate(const tta::ViewNav kind, const int32_t direction) {
  if (!list_) return;
  switch (kind) {
    case tta::kViewStep:
      list_->step(direction);
      break;
    case tta::kViewLongStep:
      list_->longStep(direction);
      break;
    case tta::kViewSectionHop:
      list_->hopSection(direction);
      break;
    case tta::kViewNextUnread:
      list_->nextUnread();
      break;
    default:
      break;
  }
}

int32_t TtaAppActivity::query(const tta::ViewQuery which) const {
  if (!list_) return 0;
  switch (which) {
    case tta::kViewArticles:
      return list_->articleCount();
    case tta::kViewSource:
      return list_->sourceIndex();
    case tta::kViewSources:
      return list_->sourceCount();
    case tta::kViewRow:
      return list_->focusRow();
    default:
      return 0;
  }
}

const char* TtaAppActivity::serveListRequest() {
  if (listIndex_.empty()) return nullptr;
  const std::string index = tta::appPath(appId_, "In", listIndex_);
  listIndex_.clear();
  if (!list_) list_ = makeUniqueNoThrow<NewsListView>(renderer);
  if (!list_) return "not enough memory";
  std::vector<std::string> read;
  tta::loadDocRead(appId_, read);
  const size_t before = read.size();
  list_->load(index.c_str(), read);
  if (list_->readList().size() != before) tta::saveDocRead(appId_, list_->readList());  // pruned
  list_->applyScriptFont();
  list_->setCursor(listSource_, listRow_);
  return nullptr;
}

void TtaAppActivity::showDocument() {
  const auto* entry = list_ ? list_->focusedEntry() : nullptr;
  if (!entry || !tta::isSafeFileName(entry->filename)) return;
  const std::string path = tta::appPath(appId_, "In", entry->filename);
  if (!Storage.exists(path.c_str())) {
    syncLog("tta %s: article missing: %s", appId_.c_str(), entry->filename.c_str());
    return;
  }
  flushValues(host_);  // the cursor the app just stored
  activityManager.goToReader(path);
}

void TtaAppActivity::onExit() {
  if (vm_.loaded() && !vm_.call(tta::Export::Exit)) stop(vm_.error());
  flushValues(host_);
  vm_.reset();
  list_.reset();
  host_.rows.reset();
  tta::engine::settle();
  const uint32_t heapAfter = ESP.getFreeHeap();
  syncLog("tta %s exit free=%u delta=%d", appId_.c_str(), static_cast<unsigned>(heapAfter),
          static_cast<int>(heapAfter) - static_cast<int>(heapBefore_));
  Activity::onExit();
}

void TtaAppActivity::prepareForSleep() { flushValues(host_); }

void TtaAppActivity::loop() {
  if (mappedInput.wasHomeGesture() || mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      host_.exitRequested) {
    if (fromDoc_ && appId_ == tta::kNewsAppId) {
      onGoHome(HomeMenuItem::NEWS);  // News is a Home row
    } else if (fromDoc_) {
      activityManager.goToTtaApps();  // the Apps list is not on the stack after the reader
    } else {
      finish();  // back to the Apps list
    }
    return;
  }
  if (vm_.loaded() && (permissions_ & tta::kPermInput) != 0) {
    if (const int32_t id = buttonId(mappedInput)) {
      runFrame(id, mappedInput.getHeldTime() >= kLongPressMs ? 1 : 0);  // ttl.h TTL_LONG / TTL_PRESS
    }
  }
  if (hasDirtyValues(host_) && millis() - host_.changedAtMs >= kSaveIdleMs) flushValues(host_);
}

void TtaAppActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  renderer.clearScreen();
  if (!error_.empty()) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, "App stopped");
    renderer.drawText(UI_10_FONT_ID, metrics.contentSidePadding, metrics.topPadding + metrics.headerHeight + 40,
                      error_.c_str());
    const auto labels = mappedInput.mapLabels("Back", "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }
  char text[tta::DisplayList::kTextBytes + 1];
  for (size_t i = 0; i < host_.list.size(); ++i) {
    const tta::DrawItem& item = host_.list[i];
    const std::string_view value = host_.list.text(item);
    value.copy(text, value.size());
    text[value.size()] = '\0';
    switch (item.op) {
      case tta::DrawOp::Header:
        GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, text);
        break;
      case tta::DrawOp::Text:
        renderer.drawText(UI_10_FONT_ID, item.x, item.y, text);
        break;
      case tta::DrawOp::BigText:
        drawBigText(renderer, value, item.y);
        break;
      case tta::DrawOp::View: {
        const int contentY = metrics.topPadding + metrics.headerHeight;
        const int contentH = std::max(1, renderer.getScreenHeight() - contentY - metrics.buttonHintsHeight);
        if (list_ && !list_->empty()) {
          list_->draw(0, contentY, width, contentH);
        } else {
          NewsListView::drawCenteredMessage(renderer, 0, contentY, width, contentH,
                                            "No news yet. Use Deliver Now on Home.");
        }
        break;
      }
      case tta::DrawOp::Rows:
        drawRows(metrics, width);
        break;
      case tta::DrawOp::Hints: {
        const char* parts[4] = {"", "", "", ""};
        char* cursor = text;
        for (auto& part : parts) {  // '\n'-separated: Back, Confirm, Left, Right
          part = cursor;
          char* end = std::strchr(cursor, '\n');
          if (!end) break;
          *end = '\0';
          cursor = end + 1;
        }
        const auto labels = mappedInput.mapLabels(parts[0], parts[1], parts[2], parts[3]);
        GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
        break;
      }
    }
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void TtaAppActivity::drawRows(const ThemeMetrics& metrics, const int width) const {
  const tta::Rows* rows = host_.rows.get();
  const int top = metrics.topPadding + metrics.headerHeight;
  const Rect area{0, top, width, renderer.getScreenHeight() - top - metrics.buttonHintsHeight};
  const int count = rows ? rows->size() : 0;
  if (count == 0) return;
  const int fit = std::max(1, (area.height - metrics.verticalSpacing) / (metrics.menuRowHeight + metrics.menuSpacing));
  const int visible = std::min(count, fit);
  const int focus = std::max(0, static_cast<int>(rows->focus()));
  const int first = std::clamp(focus - visible + 1, 0, count - visible);
  GUI.drawButtonMenu(
      renderer, area, visible, rows->focus() < 0 ? -1 : focus - first,
      [rows, first](const int i) { return rows->label(first + i); }, [](int) { return UIIcon::None; });
}
