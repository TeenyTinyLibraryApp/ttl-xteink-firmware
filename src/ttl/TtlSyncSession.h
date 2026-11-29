// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

enum class TtlSyncPhase { Manifest, Download };

struct TtlSyncStatus {
  TtlSyncPhase phase = TtlSyncPhase::Manifest;
  int index = 0;
  int total = 0;
  std::string title;
};

struct TtlSyncRunResult {
  bool ok = false;
  bool cancelled = false;
  int saved = 0;
  int skipped = 0;
  int failed = 0;
  std::string message;
};

struct TtlSyncCallbacks {
  void (*onStatus)(const TtlSyncStatus& status, void* ctx) = nullptr;
  void (*onProgress)(size_t bytes, size_t total, void* ctx) = nullptr;
  void (*pump)(void* ctx) = nullptr;
  void* ctx = nullptr;
  bool* cancel = nullptr;
};

// Full-page sync with the stored device token:
//   GET /api/sync/manifest
//   GET /api/sync/download/:id
// A missing token, or HTTP 401, ends the run so the screen can offer pairing.
// Home is not on the activity stack while this runs, so TLS has the heap.
TtlSyncRunResult ttlRunSync(const TtlSyncCallbacks& callbacks);
