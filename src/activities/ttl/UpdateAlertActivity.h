// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>

#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "ttl/TtlSyncCore.h"

// Update alert for any offer in updates.tsv (firmware or an app): the version and what's new, with
// Update / Later / Ignore this version. Ignore is saved here; Later (or Back) snoozes the alert until
// restart. The result's MenuResult action is kUpdateNow when the caller should start the update.
class UpdateAlertActivity final : public Activity {
 public:
  static constexpr int kUpdateNow = 0;

  UpdateAlertActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ttl::TtlUpdate update, std::string name);

  static bool snoozed(const ttl::TtlUpdate& update);
  // App offers: pins the build and opens TTL Sync on a sync, which installs it with the usual installer.
  static void startAppUpdate(const ttl::TtlUpdate& update);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&& lock) override;

 private:
  void done(int action);

  ttl::TtlUpdate update_;
  std::string title_;
  OptionPopup popup_;
};
