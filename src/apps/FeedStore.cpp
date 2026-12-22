// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include <HalStorage.h>

#include <algorithm>

#include "apps/AppValues.h"
#include "apps/FeedSources.h"
#include "tta/TtaDocs.h"
#include "tta/TtaLimits.h"
#include "ttl/TtlSystemFiles.h"

namespace apps {

namespace {
bool loadIndexAndRead(const std::string& appId, std::vector<ttl::TtlDocIndexEntry>& entries,
                      std::vector<std::string>& read) {
  const std::string index = tta::appPath(appId, "Out", tta::kDocIndexFile);
  if (!Storage.exists(index.c_str())) return false;
  if (!ttl::ttlLoadDocIndexFile(index.c_str(), entries)) entries.clear();
  tta::loadDocRead(appId, read);
  return true;
}
}  // namespace

bool loadFeedSources(const std::string& appId, std::vector<FeedSource>& out) {
  out.clear();
  std::vector<ttl::TtlDocIndexEntry> entries;
  std::vector<std::string> read;
  if (!loadIndexAndRead(appId, entries, read)) return false;
  feedSourcesFrom(entries, read, out);
  return true;
}

namespace {
bool inFileExists(const std::string& file, const void* ctx) {
  const auto* appId = static_cast<const std::string*>(ctx);
  return tta::isSafeFileName(file) && Storage.exists(tta::appPath(*appId, "In", file).c_str());
}
}  // namespace

NextArticle nextUnreadArticle(const std::string& appId, const std::string& currentFile) {
  std::vector<ttl::TtlDocIndexEntry> entries;
  std::vector<std::string> read;
  if (!loadIndexAndRead(appId, entries, read)) return {};
  return nextUnreadInSource(entries, read, currentFile, inFileExists, &appId);
}

namespace {
std::string statePath(const std::string& appId) { return tta::appPath(appId, "Out", "state.json"); }
}  // namespace

void openFeedSource(const std::string& appId, const int source) {
  const std::string path = statePath(appId);
  saveValue(path.c_str(), "m", 1);  // feedhome.h FH_POSTS
  saveValue(path.c_str(), "src", static_cast<uint32_t>(std::max(0, source)));
  saveValue(path.c_str(), "row", 0);
}

void saveFeedCursor(const std::string& appId, const int source, const int row) {
  const std::string path = statePath(appId);
  saveValue(path.c_str(), "src", static_cast<uint32_t>(std::max(0, source)));
  saveValue(path.c_str(), "row", static_cast<uint32_t>(std::max(0, row)));
}

}  // namespace apps
