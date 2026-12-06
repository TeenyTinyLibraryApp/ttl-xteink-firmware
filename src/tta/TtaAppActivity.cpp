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

#include "components/BigText.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr unsigned long kLongPressMs = 1000;
constexpr uint32_t kSaveIdleMs = 2000;  // one SD write per burst of taps
constexpr uint32_t kHeapReserveBytes = 24 * 1024;

uint32_t freeHeap() { return ESP.getFreeHeap(); }
uint32_t maxBlock() { return ESP.getMaxAllocHeap(); }

void syncLog(const char* format, ...) __attribute__((format(printf, 1, 2)));
void syncLog(const char* format, ...) {
  char line[160];
  va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  LOG_INF("TTA", "%s", line);
  ttlAppendSyncLog(line);
}

// Whole small file into a new buffer; false when missing, empty, too big or short.
bool readFile(const std::string& path, const uint32_t maxBytes, std::unique_ptr<uint8_t[]>& data, uint32_t& size) {
  HalFile file;
  if (!Storage.openFileForRead("TTA", path, file)) return false;
  const size_t length = file.size();
  if (length == 0 || length > maxBytes) return false;
  data = makeUniqueNoThrow<uint8_t[]>(length);
  if (!data || file.read(data.get(), length) != static_cast<int>(length)) return false;
  size = static_cast<uint32_t>(length);
  return true;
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
  heapBefore_ = freeHeap();
  syncLog("tta %s start free=%u max=%u", appId_.c_str(), static_cast<unsigned>(heapBefore_),
          static_cast<unsigned>(maxBlock()));
  if (start()) runFrame(0, 0);
  requestUpdate();
}

bool TtaAppActivity::start() {
  if (!tta::isSafeAppId(appId_)) {
    stop("bad app id");
    return false;
  }
  std::unique_ptr<uint8_t[]> data;
  uint32_t size = 0;
  tta::Manifest manifest;
  if (!readFile(tta::appPath(appId_, "System", "app.json"), tta::kMaxManifestBytes, data, size) ||
      !tta::parseManifest(std::string_view(reinterpret_cast<const char*>(data.get()), size), manifest) ||
      manifest.id != appId_) {
    stop("app.json missing or invalid");
    return false;
  }
  if (!readFile(tta::appPath(appId_, "System", manifest.entry), tta::kMaxModuleBytes, data, size)) {
    stop("app.wasm missing or too big");
    return false;
  }
  const uint32_t need = size + manifest.limits.linearBytes + manifest.limits.stackBytes + tta::kVmOverheadBytes;
  if (freeHeap() < need + kHeapReserveBytes || !ttl::ttlHeapHasRoom(manifest.limits.linearBytes + 1024)) {
    stop("not enough memory");
    return false;
  }
  Storage.mkdir(tta::appPath(appId_, "Out").c_str());
  host_.statePath = tta::appPath(appId_, "Out", "state.json");
  host_.width = static_cast<int16_t>(renderer.getScreenWidth());
  host_.height = static_cast<int16_t>(renderer.getScreenHeight());

  size_t importCount = 0;
  const tta::HostImport* imports = tta::hostImports(importCount);
  const uint32_t startMs = millis();
  if (!vm_.load(std::move(data), size, manifest.limits, imports, importCount, &host_) || !vm_.call(tta::Export::Init)) {
    stop(vm_.error());
    return false;
  }
  syncLog("tta %s %s loaded wasm=%u mem=%u stack=%u ms=%u free=%u max=%u", appId_.c_str(), manifest.version.c_str(),
          static_cast<unsigned>(size), static_cast<unsigned>(vm_.memorySize()),
          static_cast<unsigned>(manifest.limits.stackBytes), static_cast<unsigned>(millis() - startMs),
          static_cast<unsigned>(freeHeap()), static_cast<unsigned>(maxBlock()));
  return true;
}

void TtaAppActivity::stop(const char* reason) {
  error_ = reason ? reason : "stopped";
  syncLog("tta %s stopped: %s", appId_.c_str(), error_.c_str());
  vm_.reset();
}

void TtaAppActivity::runFrame(const int32_t button, const int32_t kind) {
  {
    RenderLock lock(*this);  // the render task reads host_.list and error_
    const uint32_t startMs = millis();
    const bool ok = (button == 0 || vm_.call(tta::Export::Button, button, kind)) && vm_.call(tta::Export::Draw);
    if (!ok) {
      stop(vm_.error());
    } else {
      vmMs_ = millis() - startMs;
      vmMaxMs_ = std::max(vmMaxMs_, vmMs_);
    }
  }
  requestUpdate();
}

void TtaAppActivity::stopApp() {
  if (vm_.loaded() && !vm_.call(tta::Export::Exit)) stop(vm_.error());
  flushValues(host_);
  vm_.reset();
}

void TtaAppActivity::onExit() {
  stopApp();
  const uint32_t heapAfter = freeHeap();
  syncLog("tta %s exit frames=%u vmMax=%u renderMax=%u free=%u delta=%d", appId_.c_str(),
          static_cast<unsigned>(frames_), static_cast<unsigned>(vmMaxMs_), static_cast<unsigned>(renderMaxMs_),
          static_cast<unsigned>(heapAfter), static_cast<int>(heapAfter) - static_cast<int>(heapBefore_));
  Activity::onExit();
}

void TtaAppActivity::prepareForSleep() { flushValues(host_); }

void TtaAppActivity::loop() {
  if (mappedInput.wasHomeGesture() || mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      host_.exitRequested) {
    onGoHome();
    return;
  }
  if (vm_.loaded()) {
    if (const int32_t id = buttonId(mappedInput)) {
      runFrame(id, mappedInput.getHeldTime() >= kLongPressMs ? 1 : 0);  // ttl.h TTL_LONG / TTL_PRESS
    }
  }
  if (hasDirtyValues(host_) && millis() - host_.changedAtMs >= kSaveIdleMs) flushValues(host_);
}

void TtaAppActivity::render(RenderLock&&) {
  const uint32_t startMs = millis();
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
  // T1 spike stats line (removed in T3): previous frame's numbers.
  char stats[96];
  std::snprintf(stats, sizeof(stats), "TTA heap %uK max %uK | vm %ums draw %ums eink %ums",
                static_cast<unsigned>(freeHeap() / 1024), static_cast<unsigned>(maxBlock() / 1024),
                static_cast<unsigned>(vmMs_), static_cast<unsigned>(renderMs_), static_cast<unsigned>(refreshMs_));
  renderer.drawText(SMALL_FONT_ID, metrics.contentSidePadding, metrics.topPadding + metrics.headerHeight + 24, stats);
  renderMs_ = millis() - startMs;
  renderMaxMs_ = std::max(renderMaxMs_, renderMs_);
  const uint32_t refreshStart = millis();
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  refreshMs_ = millis() - refreshStart;
  ++frames_;
  LOG_INF("TTA", "frame %u vm=%ums draw=%ums eink=%ums free=%u", static_cast<unsigned>(frames_),
          static_cast<unsigned>(vmMs_), static_cast<unsigned>(renderMs_), static_cast<unsigned>(refreshMs_),
          static_cast<unsigned>(freeHeap()));
}
