// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>

#include "activities/Activity.h"
#include "tta/TtaHost.h"
#include "tta/TtaVm.h"

// Runs one Teeny Tiny App from /TTL/System/Apps/<id>/. The app runs on the main loop (button ->
// tta_on_button, then tta_on_draw records a display list); render() replays the list. Back always
// leaves (tta_on_exit first), so a broken app cannot trap the user. A trap stops only the app.
// T1 spike: a stats line (heap, VM and render ms) is drawn under the header and summaries go to the
// TTL sync log so they reach the portal on the next sync.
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
  void stopApp();

  std::string appId_;
  tta::Vm vm_;
  tta::HostState host_;
  std::string error_;
  uint32_t heapBefore_ = 0;
  uint32_t frames_ = 0;
  uint32_t vmMs_ = 0;
  uint32_t vmMaxMs_ = 0;
  uint32_t renderMs_ = 0;
  uint32_t renderMaxMs_ = 0;
  uint32_t refreshMs_ = 0;
};
