// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <string>

#include "ttl/TtlSyncSession.h"

// Device-side helpers shared by every TTL sync run (books, news, apps): sync log line, cancel and
// pump hooks, the TLS heap floor, and one authenticated JSON fetch.
namespace ttlsync {

void logLine(const std::string& message);
// onStatus with the given row (no-op without a callback).
void notify(const TtlSyncCallbacks& callbacks, TtlSyncPhase phase, int index, int total, const std::string& title,
            const char* source = "", const char* lang = "", const char* logoId = "");
bool stopRequested(const TtlSyncCallbacks& callbacks);
void pump(const TtlSyncCallbacks& callbacks);
bool heapReady();
std::string heapHint();
// Waits briefly for the TLS heap floor; false when it never arrives.
bool waitForHeap(const TtlSyncCallbacks& callbacks);

enum class ManifestFetch { Ok, Unauthorized, Failed };
// GET `url` with the device token into `payload` (at most maxBytes).
ManifestFetch fetchManifest(const std::string& url, const std::string& token, std::string& payload, int& status,
                            size_t maxBytes);

}  // namespace ttlsync
