// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <string>

#include "ttl/TtlSyncSession.h"

// Device-side helpers shared by every TTL sync run (books, app fetch runs, apps): sync log line, cancel and
// pump hooks, the TLS heap floor, and one authenticated JSON fetch.
namespace ttlsync {

void logLine(const std::string& message);
// onStatus with the given row (no-op without a callback).
void notify(const TtlSyncCallbacks& callbacks, TtlSyncPhase phase, int index, int total, const std::string& title,
            const TtlFetchCard* card = nullptr);
bool stopRequested(const TtlSyncCallbacks& callbacks);
void pump(const TtlSyncCallbacks& callbacks);
bool heapReady();
std::string heapHint();
// Asks the screen to drop its SD font caches (the heap a sync run needs) and logs the heap after, under the
// given label. false when the screen offers no release.
bool releaseCaches(const TtlSyncCallbacks& callbacks, const std::string& label);
// Waits briefly for the given heap check; if the heap is still short, frees the caches once and waits again.
bool waitForHeapWith(const TtlSyncCallbacks& callbacks, bool (*ready)());
// The same with the TLS heap floor (book sync, app sync).
bool waitForHeap(const TtlSyncCallbacks& callbacks);

enum class ManifestFetch { Ok, Unauthorized, Failed };
// GET `url` with the device token into `payload` (at most maxBytes).
ManifestFetch fetchManifest(const std::string& url, const std::string& token, std::string& payload, int& status,
                            size_t maxBytes);

}  // namespace ttlsync
