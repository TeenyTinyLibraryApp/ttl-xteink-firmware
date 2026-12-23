// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <memory>
#include <string>

#include "activities/Activity.h"
#include "apps/AppIconBits.h"
#include "components/OptionPopup.h"
#include "ttl/TtlSyncCore.h"

// Update alert for any offer in updates.tsv (firmware or an app): the version and what's new, with
// Update / Later / Ignore this version. Ignore is saved here; Later (or Back) snoozes the alert until
// restart. The result's MenuResult action is kUpdateNow when the caller should start the update.
class UpdateAlertActivity final : public Activity {
 public:
  static constexpr int kUpdateNow = 0;

  UpdateAlertActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ttl::TtlUpdate update, std::string name,
                      bool openApp = false);
  // Opening an installed app: its alert when an update waits and is not snoozed (Update starts it; Later and
  // Ignore go on into the app), else nullptr.
  static std::unique_ptr<UpdateAlertActivity> forApp(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                     const std::string& appId);

  static bool snoozed(const ttl::TtlUpdate& update);
  // App offers: pins the build and opens TTL Sync on an apps-only run, which installs it with the usual installer.
  static void startAppUpdate(const ttl::TtlUpdate& update);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&& lock) override;

 private:
  void done(int action);

  ttl::TtlUpdate update_;
  std::string name_;
  std::string title_;
  bool openApp_ = false;
  const uint8_t* icon_ = nullptr;  // the app's (or Teeny Tiny Library's) icon above the alert
  uint8_t iconBits_[apps::kIconBytes] = {};
  OptionPopup popup_;
};
