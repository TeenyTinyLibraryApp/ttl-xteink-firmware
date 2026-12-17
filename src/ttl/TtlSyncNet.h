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

// The memory hooks a screen gives a network step. Sync runs (TtlSyncCallbacks), OTA (TtlOtaCallbacks) and the
// system-file upload all use these, so every TLS step frees and checks the heap the same way.
struct HeapGate {
  void* ctx = nullptr;
  void (*pump)(void* ctx) = nullptr;
  void (*release)(void* ctx) = nullptr;  // drops the screen's SD font caches; nullptr = nothing to free
};
HeapGate gateOf(const TtlSyncCallbacks& callbacks);

// Asks the screen to drop its SD font caches (the heap a sync run needs) and logs the heap after, under the
// given label. false when the screen offers no release.
bool releaseCaches(const HeapGate& gate, const std::string& label);
bool releaseCaches(const TtlSyncCallbacks& callbacks, const std::string& label);
// Waits briefly for the given heap check; if the heap is still short, frees the caches once and waits again.
bool waitForHeapWith(const HeapGate& gate, bool (*ready)());
bool waitForHeapWith(const TtlSyncCallbacks& callbacks, bool (*ready)());
// The same with the TLS heap floor (book sync, app sync).
bool waitForHeap(const TtlSyncCallbacks& callbacks);
// Before a TLS step that starts on a busy heap (a run's start, OTA, upload): frees the caches first, so the
// session gets the largest blocks before the heap fragments, then waits for `ready`. Logs the heap when short.
bool prepareHeap(const HeapGate& gate, bool (*ready)(), const std::string& label);
// One block of `bytes` (plus slack) fits, freeing the caches once if not. A failed allocation aborts the firmware,
// so callers check before building a large vector.
bool blockFits(const HeapGate& gate, size_t bytes, const std::string& label);

enum class ManifestFetch { Ok, Unauthorized, Failed };
// GET `url` with the device token into `payload` (at most maxBytes).
ManifestFetch fetchManifest(const std::string& url, const std::string& token, std::string& payload, int& status,
                            size_t maxBytes);

}  // namespace ttlsync
