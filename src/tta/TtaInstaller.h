// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>

#include "tta/TtaPackage.h"

// Installs a .tta package into /TTL/System/Apps/<id>/ (device side; the rules are in TtaPackage and the
// swap in TtaSwap, both host-tested). Source-agnostic: the caller hands over a package file on the SD
// card and, when it has one, the expected sha256 (catalog / portal value). The SD inbox below and the
// sync download (T7) both end up here. Nothing installs by itself: callers run it on a user action.
namespace tta {

struct InstallRequest {
  const char* path;                      // package file on the SD card
  const char* expectedSha256 = nullptr;  // 64 hex digits of the whole file, or nullptr = not checked
  bool force = false;                    // allow the same or an older build (abi/minCore still apply)
};

struct InstallResult {
  InstallError error = InstallError::None;
  char id[25] = {};
  char version[16] = {};
  bool updated = false;  // an older version was replaced (In/ and Out/ kept)
};

// Verify, stage and swap. On any error the previous version (if any) is untouched.
InstallResult installPackage(const InstallRequest& request);

// Boot: finish or undo an install that was cut short. One stat when nothing is pending.
bool recoverInstall();

// sha256 of a whole file, read in small chunks (packages, generic In files).
bool hashFile(const std::string& path, uint8_t (&digest)[32]);

// Apps/.inbox/*.tta, installed with the optional sidecar <name>.tta.sha256. Installed files are
// removed; rejected ones are renamed <name>.tta.rejected.
uint8_t inboxCount();
struct InboxReport {
  uint8_t installed = 0;
  uint8_t rejected = 0;
  std::string message;  // last result, ready to show
};
InboxReport installInbox();

}  // namespace tta
