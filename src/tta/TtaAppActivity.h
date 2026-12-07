// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>

#include "activities/Activity.h"
#include "tta/TtaHost.h"
#include "tta/TtaVm.h"

// Runs one installed Teeny Tiny App (opened from the Apps list). Lifecycle: load (manifest, memory
// cap, module), run on the main loop (button -> tta_on_button, then tta_on_draw records a display
// list; render() replays it; each call has a watchdog deadline), unload (tta_on_exit, values saved,
// VM freed). Back always leaves, so a broken app cannot trap the user; a trap stops only the app.
class TtaAppActivity final : public Activity {
 public:
  TtaAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string appId)
      : Activity("TtaApp", renderer, mappedInput), appId_(std::move(appId)) {}

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  bool start();
  void stop(const char* reason);
  void runFrame(int32_t button, int32_t kind);

  std::string appId_;
  tta::Vm vm_;
  tta::HostState host_;
  std::string error_;
  uint32_t heapBefore_ = 0;
  uint8_t permissions_ = 0;
};
