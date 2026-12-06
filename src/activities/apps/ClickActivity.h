#pragma once

#include <cstdint>

#include "activities/Activity.h"

// Click counter: first test app on the TTL app engine. Confirm adds 1; a long Confirm or Left resets;
// Back returns to Home. The count lives in apps::loadValue/saveValue under the key "click".
class ClickActivity final : public Activity {
 public:
  ClickActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Click", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override { saveIfDirty(); }
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void setCount(uint32_t count);
  void saveIfDirty();

  uint32_t count_ = 0;
  uint32_t changedAtMs_ = 0;
  bool dirty_ = false;
};
