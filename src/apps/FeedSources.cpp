// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/FeedSources.h"

#include <algorithm>

#if TTA_ENABLED
#include "tta/TtaRegistry.h"
#endif

namespace apps {

void feedSourcesFrom(const std::vector<ttl::TtlDocIndexEntry>& entries, const std::vector<std::string>& read,
                     std::vector<FeedSource>& out) {
  out.clear();
  for (const auto& entry : entries) {
    auto it = std::find_if(out.begin(), out.end(), [&](const FeedSource& s) { return s.name == entry.source; });
    if (it == out.end()) {
      out.push_back(FeedSource{entry.source, 0, 0});
      it = out.end() - 1;
    }
    ++it->total;
    if (!ttl::ttlDocIsRead(read, entry.filename)) ++it->unread;
  }
}

NextArticle nextUnreadInSource(const std::vector<ttl::TtlDocIndexEntry>& entries, const std::vector<std::string>& read,
                               const std::string& currentFile, bool (*exists)(const std::string& file, const void* ctx),
                               const void* ctx) {
  NextArticle next;
  const auto current = std::find_if(entries.begin(), entries.end(),
                                    [&](const ttl::TtlDocIndexEntry& e) { return e.filename == currentFile; });
  if (current == entries.end()) return next;
  const std::string& source = current->source;
  const auto sources = ttl::ttlDocSources(entries);
  const auto sourceIt = std::find(sources.begin(), sources.end(), source);
  const int sourceIndex = sourceIt == sources.end() ? 0 : static_cast<int>(sourceIt - sources.begin());
  const auto toc = ttl::ttlBuildDocToc(entries, source);
  bool after = false;
  for (size_t i = 0; i < toc.size(); ++i) {
    const auto& row = toc[i];
    if (row.kind != ttl::TtlDocTocKind::Article) continue;
    if (!after) {
      after = row.filename == currentFile;
      continue;
    }
    if (ttl::ttlDocIsRead(read, row.filename)) continue;
    if (exists && !exists(row.filename, ctx)) continue;
    next.found = true;
    next.file = row.filename;
    next.source = sourceIndex;
    next.row = static_cast<int>(i);
    return next;
  }
  return next;
}

bool feedAppFrom(const std::string& appId, const bool manifestFeedApp) {
  return manifestFeedApp || appId == "news" || appId == "blogs";
}

namespace {
// Last manifest flag looked up (the reader asks once per finished article, the app screens on draw).
std::string notedId;
bool notedFeed = false;
bool noted = false;
}  // namespace

void noteFeedApp(const std::string& appId, const bool manifestFeedApp) {
  notedId = appId;
  notedFeed = manifestFeedApp;
  noted = true;
}

bool isFeedApp(const std::string& appId) {
  if (feedAppFrom(appId, false)) return true;
  if (noted && notedId == appId) return notedFeed;
  bool flag = false;
#if TTA_ENABLED
  tta::Manifest manifest;
  flag = tta::readManifest(appId, manifest) && manifest.feedApp;
#endif
  noteFeedApp(appId, flag);
  return flag;
}

}  // namespace apps
