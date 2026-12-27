// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>
#include <vector>

#include "activities/Activity.h"
#include "ttl/TtlRollbackList.h"

// TTL 0.20.0 Rollback Firmware screen: lists the previous stable builds from latest.json "versions"
// (current version excluded), asks "Download & install vX.Y.Z?" and flashes the chosen build with the
// TTL OTA installer.
class TtlRollbackActivity final : public Activity {
 public:
  TtlRollbackActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TtlRollback", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return state_ == State::Loading || state_ == State::Installing; }

 private:
  enum class State { Loading, List, Empty, Error, Installing, Failed };
  State state_ = State::Loading;
  std::vector<ttl::TtlRollbackVersion> versions_;
  int focus_ = 0;
  bool loadStarted_ = false;
  int installIndex_ = -1;
  int progress_ = 0;
  std::string message_;

  void connectThenLoad();
  void load();
  void confirmInstall(int index);
  void install(int index);
};
