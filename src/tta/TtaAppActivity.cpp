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

#include "HapticFeedback.h"
#include "activities/ActivityManager.h"
#include "apps/AppIcon.h"
#include "apps/FeedSources.h"
#include "apps/NavPath.h"
#include "components/BigText.h"
#include "components/PageDots.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaAppHook.h"
#include "tta/TtaDocs.h"
#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlRedesignUi.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr unsigned long kLongPressMs = 500;  // same hold as the built-in lists
constexpr uint32_t kSaveIdleMs = 2000;
constexpr int32_t kBackButton = 6;  // ttl.h TTL_BTN_BACK (core 8)       // one SD write per burst of taps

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
  host_.view = this;
  host_.width = static_cast<int16_t>(renderer.getScreenWidth());
  host_.height = static_cast<int16_t>(renderer.getScreenHeight());
  if (const char* error = tta::loadAppVm(appId_, vm_, host_, manifest, tta::kCallBudgetMs)) {
    stop(error);
    return false;
  }
  permissions_ = manifest.permissions;
  apps::noteFeedApp(appId_, manifest.feedApp);
  vm_.setCallBudget(tta::kInitBudgetMs);
  const bool started = vm_.call(tta::Export::Init);
  vm_.setCallBudget(tta::kCallBudgetMs);
  if (!started) {
    stop(vm_.error());
    return false;
  }
  syncLog("tta %s %s start mem=%u free=%u", appId_.c_str(), manifest.version.c_str(),
          static_cast<unsigned>(vm_.memorySize()), static_cast<unsigned>(ESP.getFreeHeap()));
  return true;
}

void TtaAppActivity::stop(const char* reason) {
  error_ = reason ? reason : "stopped";
  syncLog("tta %s stopped: %s", appId_.c_str(), error_.c_str());
  vm_.reset();
}

void TtaAppActivity::runFrame(const int32_t button, const int32_t kind, const tta::TouchStep* touch) {
  bool openDoc = false;
  bool refresh = false;
  {
    RenderLock lock(*this);  // the render task reads host_.list, list_ and error_
    bool ok = true;
    bool reached = true;
    if (touch) {
      if (touch->rowsFocus >= 0 && host_.rows) host_.rows->focusAt(touch->rowsFocus);
      const bool tab = touch->seekTab >= 0;
      if ((tab || touch->seekRow >= 0) && list_) {
        // Real presses, so the app steps (and saves) its own cursor exactly as with the keys.
        reached = tta::seekTo(
            tab ? touch->seekTab : touch->seekRow, tab,
            [this, tab] { return list_ ? (tab ? list_->sourceIndex() : list_->focusRow()) : -1; },
            [this, &ok](const int32_t seek) { return ok = press(seek, tta::kTouchPress); });
      }
    }
    if (ok && (reached || button != tta::kTouchConfirm)) ok = press(button, kind);
    ok = ok && vm_.call(tta::Export::Draw);
    if (!ok && error_.empty()) stop(vm_.error());
    openDoc = ok && docRequested_;
    refresh = ok && refreshRequested_;
    docRequested_ = false;
    refreshRequested_ = false;
  }
  if (refresh) {
    activityManager.goToAppFetch(appId_);  // after the run the device restarts into this app
    return;
  }
  requestUpdate();
  if (openDoc) showDocument();
}

bool TtaAppActivity::press(const int32_t button, const int32_t kind) {
  if (button != 0) {
    // Rows view: Up/Left and Down/Right move the focus before the app hears the button.
    if (host_.rows && button >= 2 && button <= 5) {
      const int dir = button == 2 || button == 4 ? -1 : 1;
      // 0.20.4 feed Home: short press = one row, long press = one page (the visible source rows).
      if (kind == tta::kTouchLong && feedHome()) {
        moveFeedFocus(dir * feedPageRows());
      } else {
        host_.rows->move(dir);
      }
    }
    if (!vm_.call(tta::Export::Button, button, kind)) return false;
  }
  if (const char* reason = serveListRequest()) {
    stop(reason);
    return false;
  }
  return true;
}

tta::Gesture TtaAppActivity::readGesture(int& x, int& y) const {
  using Swipe = MappedInputManager::SwipeDir;
  switch (mappedInput.wasSwipe()) {
    case Swipe::Left:
      return tta::Gesture::SwipeLeft;
    case Swipe::Right:
      return tta::Gesture::SwipeRight;
    case Swipe::Up:
      return tta::Gesture::SwipeUp;
    case Swipe::Down:
      return tta::Gesture::SwipeDown;
    default:
      break;
  }
  if (mappedInput.wasScreenLongPress(x, y)) return tta::Gesture::Hold;
  if (mappedInput.wasScreenTapped(x, y)) return tta::Gesture::Tap;
  if (mappedInput.wasScreenTouchDown(x, y)) return tta::Gesture::Down;
  return tta::Gesture::None;
}

tta::Surface TtaAppActivity::shownSurface() const {
  for (size_t i = 0; i < host_.list.size(); ++i) {
    if (host_.list[i].op == tta::DrawOp::Rows) return tta::Surface::Rows;
    if (host_.list[i].op == tta::DrawOp::View) return tta::Surface::List;
  }
  return tta::Surface::None;
}

void TtaAppActivity::locate(const tta::Surface surface, const int x, const int y, tta::HitKind& hit, int& index) const {
  hit = tta::HitKind::None;
  index = -1;
  if (surface == tta::Surface::List) {
    if (!list_ || list_->empty()) return;
    if ((index = list_->tabAt(x, y)) >= 0) {
      hit = tta::HitKind::Tab;
    } else if ((index = list_->rowAt(x, y)) >= 0) {
      hit = tta::HitKind::Row;
    }
    return;
  }
  const tta::Rows* rows = host_.rows.get();
  if (surface != tta::Surface::Rows || !rows) return;
  if (feedHome()) {
    index = feedRowAt(UITheme::getInstance().getMetrics(), renderer.getScreenWidth(), x, y);
    if (index >= 0) hit = tta::HitKind::Row;
    return;
  }
  const RowsWindow window = rowsWindow(UITheme::getInstance().getMetrics(), renderer.getScreenWidth());
  const int focus = static_cast<int>(rows->focus()) - window.first;
  for (int i = 0; i < window.visible; ++i) {
    const Rect r = GUI.buttonMenuRowRect(renderer, window.area, i, focus, window.visible);
    if (x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height) {
      hit = tta::HitKind::Row;
      index = window.first + i;
      return;
    }
  }
}

bool TtaAppActivity::changes(const tta::TouchStep& step) const {
  if (step.button != tta::kTouchNone) return true;
  if (step.rowsFocus >= 0) return host_.rows && host_.rows->focus() != step.rowsFocus;
  if (step.seekRow >= 0) return list_ && list_->focusRow() != step.seekRow;
  if (step.seekTab >= 0) return list_ && list_->sourceIndex() != step.seekTab;
  return false;
}

bool TtaAppActivity::handleTouch() {
  if (!mappedInput.hasTouch()) return false;
  int x = -1;
  int y = -1;
  const tta::Gesture gesture = readGesture(x, y);
  if (gesture == tta::Gesture::None) return false;
  if (gesture == tta::Gesture::Tap && y >= 0 &&
      y < UITheme::getInstance().getMetrics().topPadding + UITheme::getInstance().getMetrics().headerHeight &&
      x < renderer.getScreenWidth() / 4 && backToHomeFeed()) {
    return true;  // header back arrow: back to Home's News / Blogs page
  }
  if (feedHome()) {
    const auto& metrics = UITheme::getInstance().getMetrics();
    const Rect button = feedSyncRect(metrics, renderer.getScreenWidth());
    if (x >= button.x && x < button.x + button.width && y >= button.y && y < button.y + button.height) {
      if (gesture == tta::Gesture::Tap) {
        haptic_feedback::touchAction();
        activityManager.goToAppFetch(appId_);
      } else if (gesture == tta::Gesture::Down && host_.rows->focus() != feedSyncRow()) {
        host_.rows->focusAt(feedSyncRow());
        requestUpdate();
      }
      return true;
    }
  }
  tta::TouchStep step;
  {
    RenderLock lock(*this);
    const tta::Surface surface = shownSurface();
    tta::HitKind hit = tta::HitKind::None;
    int index = -1;
    if (x >= 0) locate(surface, x, y, hit, index);
    step = tta::touchStep(gesture, surface, hit, index);
    // 0.20.4 feed Home: swipe up / down turns a page (sent as a long Down / Up), like a long key press.
    if (feedHome() && (gesture == tta::Gesture::SwipeUp || gesture == tta::Gesture::SwipeDown)) {
      step.kind = tta::kTouchLong;
    }
    if (!changes(step)) return true;
  }
  if (gesture == tta::Gesture::Tap || gesture == tta::Gesture::Hold) haptic_feedback::touchAction();
  runFrame(step.button, step.kind, &step);
  return true;
}

bool TtaAppActivity::refreshFeed() {
  if ((permissions_ & tta::kPermFetch) == 0) return false;  // "net.fetch" apps only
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
  const std::string index = tta::appPath(appId_, tta::isLocalOutName(listIndex_) ? "Out" : "In", listIndex_);
  listIndex_.clear();
  if (!list_) list_ = makeUniqueNoThrow<DocListView>(renderer);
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

// Feed apps (News, Blogs): the rows Home ends with the "Sync now" row (sdk/feedhome.h).
bool TtaAppActivity::feedHome() const {
  return apps::isFeedApp(appId_) && shownSurface() == tta::Surface::Rows && host_.rows && host_.rows->size() > 0 &&
         host_.rows->label(host_.rows->size() - 1).find("Sync now") != std::string::npos;
}

int TtaAppActivity::feedSyncRow() const { return host_.rows ? host_.rows->size() - 1 : -1; }

// The articles list of a source opened from Home's News / Blogs page: Back goes to that Home page.
bool TtaAppActivity::backToHomeFeed() {
  const apps::NavEntry* top = apps::navTop();
  if (!top || (top->screen != apps::NavScreen::HomeNews && top->screen != apps::NavScreen::HomeBlogs)) return false;
  if (apps::navAppOf(appId_.c_str()) != top->app || shownSurface() != tta::Surface::List) return false;
  onGoHome();
  return true;
}

void TtaAppActivity::loop() {
  const bool back = mappedInput.wasReleased(MappedInputManager::Button::Back);
  if (back && backToHomeFeed()) return;
  if (back && mappedInput.getHeldTime() >= kLongPressMs) {  // long Back: Home, from any app screen
    onGoHome();
    return;
  }
  // "back": "app": a short Back is the app's (up one level); the app calls ttl_exit at its top screen.
  if (back && host_.backInApp && vm_.loaded() && (permissions_ & tta::kPermInput) != 0) {
    runFrame(kBackButton, 0);
    if (!host_.exitRequested) return;
  }
  if (mappedInput.wasHomeGesture() || back || host_.exitRequested) {
    const bool fromHomeFeed = [&] {
      const apps::NavEntry* top = apps::navTop();
      return top && (top->screen == apps::NavScreen::HomeNews || top->screen == apps::NavScreen::HomeBlogs);
    }();
    if (!fromHomeFeed) apps::navClear();
    onGoHome(fromHomeFeed ? HomeMenuItem::NONE : HomeMenuItem::APPS);  // Home 2's Apps row
    return;
  }
  if (vm_.loaded() && (permissions_ & tta::kPermInput) != 0) {
    if (handleTouch()) return;
    if (const int32_t id = buttonId(mappedInput)) {
      if (id == 1 && feedHome() && host_.rows->focus() == feedSyncRow()) {  // "Sync now"
        activityManager.goToAppFetch(appId_);
        return;
      }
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
      case tta::DrawOp::Header: {
        const bool named =
            apps::isFeedApp(appId_) && shownSurface() == tta::Surface::List && list_ && !list_->sourceName().empty();
        GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight},
                       named ? list_->sourceName().c_str() : text);
      } break;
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
          DocListView::drawCenteredMessage(renderer, 0, contentY, width, contentH, "Nothing here yet.");
        }
        break;
      }
      case tta::DrawOp::Rows:
        if (feedHome()) {
          drawFeedHome(metrics, width);
        } else {
          drawRows(metrics, width);
        }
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

TtaAppActivity::RowsWindow TtaAppActivity::rowsWindow(const ThemeMetrics& metrics, const int width) const {
  const tta::Rows* rows = host_.rows.get();
  const int top = metrics.topPadding + metrics.headerHeight;
  const Rect area{0, top, width, renderer.getScreenHeight() - top - metrics.buttonHintsHeight};
  const int count = rows ? rows->size() : 0;
  if (count == 0) return RowsWindow{area, 0, 0};
  const int fit = std::max(1, (area.height - metrics.verticalSpacing) / (metrics.menuRowHeight + metrics.menuSpacing));
  const int visible = std::min(count, fit);
  const int focus = std::max(0, static_cast<int>(rows->focus()));
  return RowsWindow{area, visible, std::clamp(focus - visible + 1, 0, count - visible)};
}

void TtaAppActivity::drawRows(const ThemeMetrics& metrics, const int width) const {
  const tta::Rows* rows = host_.rows.get();
  const RowsWindow window = rowsWindow(metrics, width);
  if (window.visible == 0) return;
  const int first = window.first;
  GUI.drawButtonMenu(
      renderer, window.area, window.visible,
      rows->focus() < 0 ? -1 : std::max(0, static_cast<int>(rows->focus())) - first,
      [rows, first](const int i) { return rows->label(first + i); }, [](int) { return UIIcon::None; });
}

namespace {
constexpr int kFeedRowH = 74;
constexpr int kFeedSyncH = 64;
constexpr int kFeedSyncGap = 16;
struct FeedWindow;
FeedWindow feedWindow(const tta::Rows& rows, const ThemeMetrics& metrics, const GfxRenderer& renderer);
constexpr int kSyncIcon[16] = {
    0x0000, 0x0000, 0x0F90, 0x1070, 0x2070, 0x2000, 0x2000, 0x2000,
    0x2000, 0x2000, 0x2000, 0x7000, 0x7010, 0x13C0, 0x0000, 0x0000,
};  // circular arrows, 16x16, 1 = ink

void dottedRule(const GfxRenderer& renderer, const int x, const int y, const int length) {
  for (int i = 0; i < length; i += 2) renderer.drawPixel(x + i, y, true);
}

void greyOut(const GfxRenderer& renderer, const int font, const int x, const int y, const char* text) {
  const int w = renderer.getTextWidth(font, text);
  const int h = renderer.getLineHeight(font);
  for (int row = 0; row < h; ++row) {
    for (int col = (row & 1); col < w; col += 2) renderer.drawPixel(x + col, y + row, false);
  }
}
}  // namespace

Rect TtaAppActivity::feedSyncRect(const ThemeMetrics& metrics, const int width) const {
  const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight - kFeedSyncGap;
  return Rect{metrics.contentSidePadding, bottom - kFeedSyncH, width - 2 * metrics.contentSidePadding, kFeedSyncH};
}

namespace {
struct FeedWindow {
  int top;
  int visible;
  int first;
  int sources;
  int cont;
  int listTop;
};

bool feedHasContinue(const tta::Rows& rows) { return rows.size() > 1 && rows.type(0) == tta::kRowProgress; }

FeedWindow feedWindow(const tta::Rows& rows, const ThemeMetrics& metrics, const GfxRenderer& renderer) {
  const int top = metrics.topPadding + metrics.headerHeight;
  const int syncTop = renderer.getScreenHeight() - metrics.buttonHintsHeight - kFeedSyncGap - kFeedSyncH;
  const int cont = feedHasContinue(rows) ? 1 : 0;
  constexpr int kCardH = 168;
  constexpr int kSourcesLabelH = 28;
  const int listTop = cont ? top + 8 + kCardH + kSourcesLabelH : top;
  const int visible = std::max(1, (syncTop - kFeedSyncGap - listTop) / kFeedRowH);
  const int size = rows.size();
  const bool empty = size > 0 && rows.type(0) == tta::kRowHeader;
  const int sources = empty ? 0 : std::max(0, size - 1 - cont);
  const int focus = std::max(0, static_cast<int>(rows.focus()));
  const int focusSource = std::max(0, focus - cont);
  // 0.20.4: whole pages, so a long press / swipe moves exactly one screen and the page dots follow it.
  const int first = sources <= visible ? 0 : std::min(focusSource / visible, (sources - 1) / visible) * visible;
  return FeedWindow{top, visible, first, sources, cont, listTop};
}

void feedContinueMeta(const std::string& appId, std::string& title, std::string& source) {
  title.clear();
  source.clear();
  std::unique_ptr<uint8_t[]> data;
  uint32_t size = 0;
  if (!tta::readFile(tta::appPath(appId, "Out", "_open.txt"), 96, data, size, true)) return;
  std::string open(reinterpret_cast<const char*>(data.get()), size);
  const size_t tab = open.find('\t');
  std::string file = open.substr(0, tab == std::string::npos ? open.size() : tab);
  while (!file.empty() && (file.back() == '\n' || file.back() == '\r')) file.pop_back();
  if (file.empty()) return;
  if (!tta::readFile(tta::appPath(appId, "Out", "_index.tsv"), 48 * 1024, data, size, true)) return;
  const std::string_view index(reinterpret_cast<const char*>(data.get()), size);
  size_t pos = 0;
  while (pos < index.size()) {
    size_t end = index.find('\n', pos);
    if (end == std::string_view::npos) end = index.size();
    std::string_view line = index.substr(pos, end - pos);
    pos = end + 1;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty() || line.front() == '#') continue;
    const size_t t1 = line.find('\t');
    if (t1 == std::string_view::npos || line.substr(0, t1) != file) continue;
    const size_t t2 = line.find('\t', t1 + 1);
    if (t2 == std::string_view::npos) return;
    source.assign(line.substr(t1 + 1, t2 - t1 - 1));
    const size_t t3 = line.find('\t', t2 + 1);
    if (t3 == std::string_view::npos) return;
    const size_t t4 = line.find('\t', t3 + 1);
    const size_t titleEnd = t4 == std::string_view::npos ? line.size() : t4;
    title.assign(line.substr(t3 + 1, titleEnd - t3 - 1));
    return;
  }
}

int feedPercent(const std::string& label) {
  const size_t slash = label.rfind('/');
  if (slash == std::string::npos || slash == 0) return 0;
  size_t i = slash;
  while (i > 0 && label[i - 1] >= '0' && label[i - 1] <= '9') --i;
  int value = 0;
  for (; i < slash; ++i) value = value * 10 + (label[i] - '0');
  return std::clamp(value, 0, 100);
}
}  // namespace

// Feed app Home (News, Blogs, Magazine): move the rows focus `step` selectable rows without wrapping.
void TtaAppActivity::moveFeedFocus(const int step) {
  tta::Rows* rows = host_.rows.get();
  if (!rows || step == 0) return;
  const int dir = step < 0 ? -1 : 1;
  for (int left = step * dir, at = static_cast<int>(rows->focus()); left > 0 && at >= 0; --left) {
    int next = at + dir;
    while (next >= 0 && next < rows->size() && !rows->focusAt(next)) next += dir;
    if (next < 0 || next >= rows->size()) break;  // stop at the first / last row
    at = next;
  }
}

// Visible source rows on the feed Home = one page.
int TtaAppActivity::feedPageRows() const {
  return host_.rows ? feedWindow(*host_.rows, UITheme::getInstance().getMetrics(), renderer).visible : 1;
}

int TtaAppActivity::feedRowAt(const ThemeMetrics& metrics, const int width, const int x, const int y) const {
  const tta::Rows* rows = host_.rows.get();
  if (!rows || x < 0 || x >= width) return -1;
  const FeedWindow w = feedWindow(*rows, metrics, renderer);
  if (w.cont && y >= w.top && y < w.top + 8 + 168) return 0;
  if (y < w.listTop) return -1;
  const int i = (y - w.listTop) / kFeedRowH;
  if (i >= w.visible || w.first + i >= w.sources) return -1;
  return w.cont + w.first + i;
}

void TtaAppActivity::drawFeedHome(const ThemeMetrics& metrics, const int width) const {
  const tta::Rows* rows = host_.rows.get();
  if (!rows) return;
  const FeedWindow w = feedWindow(*rows, metrics, renderer);
  const int x = metrics.contentSidePadding;
  const int right = width - metrics.contentSidePadding;
  const int focus = static_cast<int>(rows->focus());
  const bool invert = GUI.homeStyleSelectionInvertsText();
  constexpr int kNameFont = UI_12_FONT_ID;
  constexpr int kCountFont = UI_10_FONT_ID;
  if (w.cont) {
    constexpr int kCardH = 168;
    const int cardY = w.top + 8;
    const bool cardFocused = focus == 0;
    if (!BoardConfig::hasTouch()) {
      // Redesign: flat continue block between rules, icon box, "CONTINUE · source", progress on the right.
      std::string title, source;
      feedContinueMeta(appId_, title, source);
      if (title.empty()) {
        title = rows->label(0);
        const size_t cut = title.rfind("  [");
        if (cut != std::string::npos) title.resize(cut);
      }
      if (cardFocused) ttl::ui::ditherFill(renderer, x, cardY + 2, right - x, kCardH - 4);
      renderer.drawLine(x, cardY, right, cardY, true);
      renderer.drawLine(x, cardY + kCardH - 1, right, cardY + kCardH - 1, true);
      const uint8_t* icon = apps::builtinIcon("Recent");
      ttl::ui::drawIconBox(renderer, x + 4, cardY + kCardH / 2 - ttl::ui::kIconBox / 2, icon);
      const int tx = x + 4 + ttl::ui::kIconBox + 14;
      constexpr int kProgW = 96;
      const int textW = right - 8 - kProgW - 16 - tx;
      std::string label = "CONTINUE";
      if (!source.empty()) label += " · " + source;
      std::transform(label.begin(), label.end(), label.begin(),
                     [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
      renderer.drawText(SMALL_FONT_ID, tx, cardY + 18,
                        renderer.truncatedText(SMALL_FONT_ID, label.c_str(), textW).c_str(), true);
      const auto lines = renderer.wrappedText(UI_12_FONT_ID, title.c_str(), textW, 3, EpdFontFamily::BOLD);
      const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
      int ty = cardY + 44;
      for (const auto& line : lines) {
        renderer.drawText(UI_12_FONT_ID, tx, ty, line.c_str(), true, EpdFontFamily::BOLD);
        ty += titleH;
      }
      const int pct = feedPercent(rows->label(0));
      char pctText[8];
      std::snprintf(pctText, sizeof(pctText), "%d%%", pct);
      const int px = right - 8 - kProgW;
      const int pctW = renderer.getTextWidth(UI_10_FONT_ID, pctText, EpdFontFamily::BOLD);
      renderer.drawText(UI_10_FONT_ID, right - 8 - pctW, cardY + kCardH / 2 - 30, pctText, true, EpdFontFamily::BOLD);
      ttl::ui::drawProgress(renderer, px, cardY + kCardH / 2 - 2, kProgW, 12, pct);
      const char* group = appId_ == "blogs" ? "BLOGS" : appId_ == "magazine" ? "ISSUES" : "SOURCES";
      renderer.drawText(SMALL_FONT_ID, x + 4, cardY + kCardH + 8, group, true);
    } else {
      if (cardFocused) GUI.drawHomeStyleSelection(renderer, Rect{x, cardY, right - x, kCardH});
      renderer.drawRoundedRect(x, cardY, right - x, kCardH, 2, 12, true);
      std::string title, source;
      feedContinueMeta(appId_, title, source);
      // 0.20.4: the card names the article's source instead of "Continue Reading".
      if (!source.empty()) {
        const std::string src = renderer.truncatedText(SMALL_FONT_ID, source.c_str(), right - x - 32);
        renderer.drawText(SMALL_FONT_ID, x + 16, cardY + 12, src.c_str(), true);
      }
      if (title.empty()) {
        title = rows->label(0);
        const size_t cut = title.rfind("  [");
        if (cut != std::string::npos) title.resize(cut);
      }
      const int textW = right - x - 32;
      const auto lines = renderer.wrappedText(UI_12_FONT_ID, title.c_str(), textW, 2, EpdFontFamily::BOLD);
      const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
      int ty = cardY + 40;
      for (const auto& line : lines) {
        renderer.drawText(UI_12_FONT_ID, x + 16, ty, line.c_str(), true, EpdFontFamily::BOLD);
        ty += titleH;
      }
      const int pct = feedPercent(rows->label(0));
      char pctText[8];
      std::snprintf(pctText, sizeof(pctText), "%d%%", pct);
      const int pctW = renderer.getTextWidth(UI_10_FONT_ID, pctText, EpdFontFamily::BOLD);
      const int barY = cardY + kCardH - 28;
      const int barX = x + 16;
      const int barW = right - x - 32 - pctW - 12;
      renderer.drawRoundedRect(barX, barY, barW, 12, 1, 6, true);
      const int fill = std::max(0, (barW - 4) * pct / 100);
      if (fill > 0) renderer.fillRoundedRect(barX + 2, barY + 2, fill, 8, 4, Color::Black);
      renderer.drawText(UI_10_FONT_ID, right - 16 - pctW, barY - 4, pctText, true, EpdFontFamily::BOLD);
      const char* group = appId_ == "blogs" ? "BLOGS" : appId_ == "magazine" ? "ISSUES" : "SOURCES";
      renderer.drawText(SMALL_FONT_ID, x + 4, cardY + kCardH + 8, group, true);
    }
  }

  if (w.sources == 0 && rows->size() > 0 && !w.cont) {
    const std::string empty = rows->label(0);
    renderer.drawText(kNameFont, x + 8, w.top + 24, empty.c_str(), true);
  }
  for (int i = w.first; i < w.sources && i < w.first + w.visible; ++i) {
    const int y = w.listTop + (i - w.first) * kFeedRowH;
    const bool focused = w.cont + i == focus;
    if (focused) {
      if (BoardConfig::hasTouch())
        GUI.drawHomeStyleSelection(renderer, Rect{x, y + 4, right - x, kFeedRowH - 8});
      else
        ttl::ui::ditherFill(renderer, x, y + 2, right - x, kFeedRowH - 4);
    }
    const bool black = BoardConfig::hasTouch() ? !(focused && invert) : true;
    const int cy = y + kFeedRowH / 2;
    if (!BoardConfig::hasTouch()) {
      const uint8_t* icon = apps::builtinIcon(appId_ == "blogs"      ? "Recent"
                                              : appId_ == "magazine" ? "Bookmark"
                                                                     : "Library");
      ttl::ui::drawIconBox(renderer, x + 4, cy - ttl::ui::kIconBox / 2, icon);
    }
    // Counter rows read "<name>  <unread>".
    std::string label = rows->label(w.cont + i);
    std::string count = "0";
    if (const size_t at = label.rfind("  "); at != std::string::npos) {
      count = label.substr(at + 2);
      label.resize(at);
    }
    const bool unread = count != "0";
    const int nameH = renderer.getLineHeight(kNameFont);
    const std::string name = renderer.truncatedText(kNameFont, label.c_str(), right - x - 16 - 64);
    const int nameX = BoardConfig::hasTouch() ? x + 12 : x + 4 + ttl::ui::kIconBox + 14;
    if (!unread && !focused) {
      renderer.drawText(kNameFont, nameX, cy - nameH / 2, name.c_str(), true);
      greyOut(renderer, kNameFont, nameX, cy - nameH / 2, name.c_str());
    } else {
      renderer.drawText(kNameFont, nameX, cy - nameH / 2, name.c_str(), black, EpdFontFamily::BOLD);
    }
    const int countW = renderer.getTextWidth(kCountFont, count.c_str());
    const int countH = renderer.getLineHeight(kCountFont);
    if (!unread) {
      renderer.drawText(kCountFont, right - 12 - countW - 8, cy - countH / 2, count.c_str(), true);
      greyOut(renderer, kCountFont, right - 12 - countW - 8, cy - countH / 2, count.c_str());
    } else {
      constexpr int h = 30;
      const int pillW = std::max(h, countW + 18);
      const int px = right - 12 - pillW;
      renderer.fillRoundedRect(px, cy - h / 2, pillW, h, h / 2, focused && invert ? Color::White : Color::Black);
      renderer.drawText(kCountFont, px + (pillW - countW) / 2, cy - countH / 2, count.c_str(), focused && invert);
    }
    if (i + 1 < w.sources) dottedRule(renderer, x + 8, y + kFeedRowH - 1, right - x - 16);
  }
  // 0.20.3: more sources than fit -> vertical page dots in the left margin (shared helper).
  if (w.sources > w.visible) {
    const int pages = pageCountFor(w.sources, w.visible);
    int current = pageForTop(w.first, w.visible, pages);
    if (w.first + w.visible >= w.sources) current = pages - 1;
    const int listH = w.visible * kFeedRowH;
    drawPageDots(renderer, 9, w.listTop + listH / 2, listH - 8, pages, current);
  }
  // "Sync now" button at the bottom.
  const Rect b = feedSyncRect(metrics, width);
  const bool syncFocused = focus == feedSyncRow();
  if (!BoardConfig::hasTouch()) {
    ttl::ui::drawButton(renderer, b.x, b.y, b.width, b.height, "Sync now", syncFocused);
  } else {
    renderer.fillRoundedRect(b.x, b.y, b.width, b.height, 8, Color::White);
    renderer.drawRoundedRect(b.x, b.y, b.width, b.height, syncFocused ? 3 : 2, 8, true);
    if (syncFocused) renderer.drawRoundedRect(b.x + 4, b.y + 4, b.width - 8, b.height - 8, 1, 6, true);
    const char* text = "Sync now";
    const int textW = renderer.getTextWidth(kNameFont, text);
    const int textH = renderer.getLineHeight(kNameFont);
    const int iconX = b.x + (b.width - textW - 16 - 10) / 2;
    const int iconY = b.y + (b.height - 16) / 2;
    for (int r = 0; r < 16; ++r) {
      for (int c = 0; c < 16; ++c) {
        if ((kSyncIcon[r] >> (15 - c)) & 1) renderer.fillRect(iconX + c * 3 / 2, iconY + r * 3 / 2, 2, 2, true);
      }
    }
    renderer.drawText(kNameFont, iconX + 16 * 3 / 2 + 10, b.y + (b.height - textH) / 2, text, true,
                      EpdFontFamily::BOLD);
  }
}
