// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class TtlSyncPhase { Manifest, Download };

// One card of an app fetch run; the app chose every field (tta-apps/sdk/ttl.h, host API v4).
struct TtlFetchCard {
  std::string heading;  // screen header ("Newspaper"); empty = the app's name
  std::string caption;  // centred under the logo ("BBC Tamil")
  std::string logo;     // full path of a 1-bit BMP (<= 64x64) in the app's In/; empty = none
  std::string lang;     // script hint ("ta"); may be empty
  std::string before;   // text above the big word
  std::string big;      // the one word drawn big; may be empty
  std::string after;    // text below it
  bool empty() const { return caption.empty() && before.empty() && big.empty() && after.empty(); }
};

struct TtlSyncStatus {
  TtlSyncPhase phase = TtlSyncPhase::Manifest;
  int index = 0;
  int total = 0;
  std::string title;
  TtlFetchCard card;  // app fetch runs: what the card shows; empty for books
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
  // Book sync: the books saved this run (fetch runs list none).
  std::vector<TtlSyncItem> items;
};

struct TtlSyncCallbacks {
  void (*onStatus)(const TtlSyncStatus& status, void* ctx) = nullptr;
  void (*onProgress)(size_t bytes, size_t total, void* ctx) = nullptr;
  void (*pump)(void* ctx) = nullptr;
  // Fetch runs: free what the screen can rebuild (SD font caches) before giving up on low heap.
  void (*releaseMemory)(void* ctx) = nullptr;
  // Fetch runs: a stage after the first asked for a script font (tta::fetchScript) for the cards to come.
  void (*applyScript)(void* ctx, int32_t script) = nullptr;
  void* ctx = nullptr;
  bool* cancel = nullptr;
  // Skip (sync UI): set by the screen to skip only the book or article being synced now; the run clears it
  // once that item is skipped and carries on with the next one. nullptr = no Skip.
  bool* skip = nullptr;
};

// Full-page sync with the stored device token:
//   GET /api/sync/manifest
//   GET /api/sync/download/:id
// A missing token, or HTTP 401, ends the run so the screen can offer pairing.
// Home is not on the activity stack while this runs, so TLS has the heap.
TtlSyncRunResult ttlRunSync(const TtlSyncCallbacks& callbacks);

// App fetch run (Teeny Tiny Apps "net.fetch", host API v4), Wi-Fi up: runs the app's queue
// (Out/_fetch.tsv) file by file into its In/, writes Out/_fetched.tsv, then calls the app's
// tta_on_fetch(stage, status) with TLS closed and no screen; repeats while the app asks for another
// queue. Stage 0 (before Wi-Fi) is the caller's. A low-memory stop schedules a capped resume.
TtlSyncRunResult ttlRunAppFetch(const std::string& appId, const TtlSyncCallbacks& callbacks, bool runStage0 = false,
                                bool allowRetrySchedule = true);
