// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "tta/TtaManifest.h"

// Installed Teeny Tiny Apps on the SD card: /TTL/System/Apps/<id>/{System,In,Out}/. The one place
// that scans, loads and uninstalls app folders. Nothing here runs on Home paint: the Apps screen
// scans when it opens.
namespace tta {

struct AppEntry {
  char id[25];
  char name[33];
  char icon[13];
  AppStatus status;
};

// Folders with a valid System/app.json whose id matches the folder, by name, at most kMaxApps.
std::vector<AppEntry> scanApps();

// Validated manifest + module bytes for one installed app. nullptr on success, else a short reason.
const char* loadApp(const std::string& id, Manifest& manifest, std::unique_ptr<uint8_t[]>& code, uint32_t& codeSize);

// Files (not folders) in the app's Out/, for the Out quota.
uint8_t outFileCount(const std::string& id);

// Removes the app now (System, In) and parks Out in Apps/.pending/<id>/Out (files merged into an
// older pending folder, newest wins). Out moves first, so a power cut never loses Out data.
bool uninstallApp(const std::string& id);

}  // namespace tta
