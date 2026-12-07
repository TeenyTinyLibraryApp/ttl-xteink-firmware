// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <string>

#include "ttl/TtlSyncSession.h"

#ifndef TTA_ENABLED
#define TTA_ENABLED 0
#endif

struct TtlAppSyncResult {
  int changed = 0;  // apps installed, updated or removed this run
  int failed = 0;
  bool unauthorized = false;  // 401: the device token is no longer valid
  bool cancelled = false;
  std::string message;  // empty when there was nothing to do
};

// Teeny Tiny Apps leg of a TTL sync, after the books (TLS is closed, Home is off the stack):
//   GET  /api/device/apps?core=&abi=            what the user asked for (their taps; nothing auto-updates)
//   GET  /api/device/apps/:id/:build/download   wanted builds -> tta::installPackage (sha256 checked)
//   removals: Out parked in Apps/.pending/<id>/Out, app deleted
//   PUT  /api/device/apps/:id/out?name=<file>   every parked Out file, deleted locally once the portal has it
//   POST /api/device/apps/report                installed state, only when the server's view is stale
// Each step is idempotent, so a power cut or a failed request is simply retried by the next sync.
TtlAppSyncResult ttlRunAppSync(const TtlSyncCallbacks& callbacks, const std::string& token);
