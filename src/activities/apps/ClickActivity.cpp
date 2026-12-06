#include "activities/apps/ClickActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <cstdio>

#include "apps/AppValues.h"
#include "apps/ClickCounter.h"
#include "components/BigText.h"
#include "components/UITheme.h"

namespace {

constexpr const char* kKey = "click";
constexpr unsigned long kResetHoldMs = 1000;
constexpr uint32_t kSaveIdleMs = 2000;  // one SD write per burst of taps

}  // namespace

void ClickActivity::onEnter() {
  Activity::onEnter();
  count_ = apps::sanitizeClickCount(apps::loadValue(kKey, 0));
  requestUpdate();
}

void ClickActivity::onExit() {
  saveIfDirty();
  Activity::onExit();
}

void ClickActivity::saveIfDirty() {
  if (!dirty_) return;
  dirty_ = !apps::saveValue(kKey, count_);  // a failed write stays dirty and is retried
  changedAtMs_ = millis();
}

void ClickActivity::setCount(const uint32_t count) {
  count_ = count;
  dirty_ = true;
  changedAtMs_ = millis();
  requestUpdate();
}

void ClickActivity::loop() {
  if (mappedInput.wasHomeGesture() || mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    setCount(mappedInput.getHeldTime() >= kResetHoldMs ? 0 : apps::nextClickCount(count_));
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    setCount(0);
  }
  if (dirty_ && millis() - changedAtMs_ >= kSaveIdleMs) saveIfDirty();
}

void ClickActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, "Click");
  char text[12];
  std::snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(count_));
  drawBigText(renderer, text, renderer.getScreenHeight() / 2 + 50);
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "+1", "Clear", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
