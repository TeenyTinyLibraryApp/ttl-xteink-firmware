// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ttl/TtlSyncCore.h"

// Feed apps (News, Blogs) on Home and in the reader (TTL layer). One shared helper reads an app's
// Out/_index.tsv and Out/read.txt: the sources with their unread counts (Home's News / Blogs pages) and the
// next unread article of one source (the reader opens it at the end of an article).
namespace apps {

struct FeedSource {
  std::string name;
  uint16_t unread = 0;
  uint16_t total = 0;
};

// Sources in first-seen order of the index (= the app's own source order), with unread counts.
void feedSourcesFrom(const std::vector<ttl::TtlDocIndexEntry>& entries, const std::vector<std::string>& read,
                     std::vector<FeedSource>& out);

// Reads the app's index and read list once (SD), fills out. False when the app has no index.
bool loadFeedSources(const std::string& appId, std::vector<FeedSource>& out);

struct NextArticle {
  bool found = false;
  std::string file;  // In/ file name
  int source = 0;    // source index
  int row = 0;       // toc row of the article (as DocListView::setCursor takes)
};

// The first unread article after currentFile in the same source whose file is on the card (exists(file)).
// Never wraps and never leaves the source.
NextArticle nextUnreadInSource(const std::vector<ttl::TtlDocIndexEntry>& entries, const std::vector<std::string>& read,
                               const std::string& currentFile, bool (*exists)(const std::string& file, const void* ctx),
                               const void* ctx);

// Same, reading the app's index and read list and checking In/ files on the SD card.
NextArticle nextUnreadArticle(const std::string& appId, const std::string& currentFile);

// True for the feed apps that use the 3-screen layout (sources, articles, reader): News and Blogs by id
// (installed builds without the flag keep working), or any app whose manifest says "feedApp": true.
bool isFeedApp(const std::string& appId);

// Pure rule behind isFeedApp (host-tested).
bool feedAppFrom(const std::string& appId, bool manifestFeedApp);

// Remembers a loaded manifest's flag (called when an app starts), so its screens need no card read.
void noteFeedApp(const std::string& appId, bool manifestFeedApp);

// Opens the app straight on one source's articles (writes its stored mode / source / row).
void openFeedSource(const std::string& appId, int source);

// Stores the app's list cursor (source, toc row) so the list comes back on that article.
void saveFeedCursor(const std::string& appId, int source, int row);

}  // namespace apps
