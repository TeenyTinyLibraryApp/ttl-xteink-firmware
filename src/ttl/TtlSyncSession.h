// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class TtlSyncPhase { Manifest, Download };

// How TTL Sync opens: its menu, Deliver Now (user), or a capped low-memory auto-resume of it.
enum class TtlNewsStart : uint8_t { None, Deliver, Resume };

struct TtlSyncStatus {
  TtlSyncPhase phase = TtlSyncPhase::Manifest;
  int index = 0;
  int total = 0;
  std::string title;
  std::string source;  // news: the article's source ("BBC Tamil"); empty for books
  std::string lang;    // news: article language from the portal ("ta"); may be empty
  std::string logoId;  // news: source id for /TTL/System/News/Logos/<id>.bmp; empty = no logo
};

// One book or article on the card that the result screen can open.
struct TtlSyncItem {
  std::string title;
  std::string subtitle;
  std::string path;
};

struct TtlSyncRunResult {
  bool ok = false;
  bool cancelled = false;
  int saved = 0;
  int skipped = 0;
  int failed = 0;
  int removed = 0;
  std::string message;
  // Book sync: the books saved this run. News: every current article on the card.
  std::vector<TtlSyncItem> items;
};

struct TtlSyncCallbacks {
  void (*onStatus)(const TtlSyncStatus& status, void* ctx) = nullptr;
  void (*onProgress)(size_t bytes, size_t total, void* ctx) = nullptr;
  void (*pump)(void* ctx) = nullptr;
  // News: free what the screen can rebuild (SD font caches) before giving up on low heap.
  void (*releaseMemory)(void* ctx) = nullptr;
  void* ctx = nullptr;
  bool* cancel = nullptr;
};

// Full-page sync with the stored device token:
//   GET /api/sync/manifest
//   GET /api/sync/download/:id
// A missing token, or HTTP 401, ends the run so the screen can offer pairing.
// Home is not on the activity stack while this runs, so TLS has the heap.
TtlSyncRunResult ttlRunSync(const TtlSyncCallbacks& callbacks);

// Live news with the same loop:
//   GET /api/device/news?format=tsv  (streamed to /TTL/System/In/news-manifest.tsv)
//   GET /api/device/news/:id         (one article at a time, after TLS is closed)
// Saves into /TTL/News, always rewrites news-index.tsv, and deletes stale news-*.epub files.
TtlSyncRunResult ttlRunNewsSync(const TtlSyncCallbacks& callbacks);
