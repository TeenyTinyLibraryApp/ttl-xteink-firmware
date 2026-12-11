// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include <HalStorage.h>

#include "apps/AppPrefs.h"

namespace apps {
namespace {

constexpr char kDir[] = "/TTL/System/Engine";
constexpr char kPath[] = "/TTL/System/Engine/apps.tsv";
constexpr char kTmpPath[] = "/TTL/System/Engine/apps.tsv.tmp";
constexpr char kOldBadgePath[] = "/TTL/System/Engine/badge.bin";  // one global badge (core <= 6)
constexpr char kNewsManifest[] = "/TTL/System/Apps/news/System/app.json";
constexpr size_t kMaxBytes = 2048;

}  // namespace

AppPrefs loadPrefs() {
  std::string text;
  if (!Storage.exists(kPath) && Storage.exists(kTmpPath)) Storage.rename(kTmpPath, kPath);  // cut after remove
  if (!Storage.exists(kPath)) {
    if (Storage.exists(kOldBadgePath)) Storage.remove(kOldBadgePath);  // replaced by per-app badges, not migrated
    // First run after core 6: News keeps its Home tile (it had a fixed Home row before).
    AppPrefs prefs;
    if (Storage.exists(kNewsManifest)) setPinned(prefs, "news", true);
    return prefs;
  }
  if (!Storage.readFileToString("APP", kPath, kMaxBytes, text)) return {};
  return parsePrefs(text);
}

bool savePrefs(const AppPrefs& prefs) {
  const std::string text = formatPrefs(prefs);
  Storage.mkdir(kDir);
  HalFile file;
  if (!Storage.openFileForWrite("APP", kTmpPath, file)) return false;
  const bool written = file.write(text.data(), text.size()) == text.size();
  if (!file.close() || !written) {
    Storage.remove(kTmpPath);
    return false;
  }
  Storage.remove(kPath);
  return Storage.rename(kTmpPath, kPath);
}

}  // namespace apps
