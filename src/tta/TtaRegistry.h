// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <HalStorage.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"

// Installed Teeny Tiny Apps on the SD card: /TTL/System/Apps/<id>/{System,In,Out}/. The one place
// that scans, loads and uninstalls app folders. Nothing here runs on Home paint: the Apps screen
// scans when it opens.
namespace tta {

struct AppEntry {
  char id[25];
  char name[33];
  char icon[13];
  char version[16];
  uint32_t build;
  AppStatus status;
  bool canFetch;  // "net.fetch": the app has a sync half and joins One Sync
};

// Storage helpers shared with the installer: one directory loop for every caller. visit() returns
// false to stop. `entry` is open for the duration of the call.
using EntryVisitor = bool (*)(HalFile& entry, std::string_view name, void* context);
void forEachEntry(const std::string& path, EntryVisitor visit, void* context);
// Whole small file into a new buffer; false when missing, empty, too big or short. With head, a bigger
// file gives its first maxBytes instead.
bool readFile(const std::string& path, uint32_t maxBytes, std::unique_ptr<uint8_t[]>& data, uint32_t& size,
              bool head = false);
// System/app.json of an installed app, validated; its id must equal the folder name.
bool readManifest(const std::string& id, Manifest& manifest);

// Folders with a valid System/app.json whose id matches the folder, by name, at most kMaxApps.
std::vector<AppEntry> scanApps();

// Validated manifest + module bytes for one installed app. nullptr on success, else a short reason.
const char* loadApp(const std::string& id, Manifest& manifest, std::unique_ptr<uint8_t[]>& code, uint32_t& codeSize);

// System/icon.bin (core 7): false when missing or not exactly kIconBytes.
bool readIcon(const std::string& id, uint8_t* icon);  // icon: kIconBytes

// Files (not folders) in the app's Out/, for the Out quota.
uint8_t outFileCount(const std::string& id);

// Removes the app now (System, In) and parks Out in Apps/.pending/<id>/Out (files merged into an
// older pending folder, newest wins). Out moves first, so a power cut never loses Out data.
bool uninstallApp(const std::string& id);

}  // namespace tta
