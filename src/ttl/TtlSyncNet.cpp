// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSyncNet.h"

#include <Arduino.h>
#include <HalStorage.h>

#include <algorithm>
#include <cstdio>

#include "network/HttpDownloader.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSystemFiles.h"

namespace ttlsync {

void logLine(const std::string& message) {
  std::string clean = message;
  std::replace_if(clean.begin(), clean.end(), [](const char c) { return c == '\n' || c == '\r'; }, ' ');
  ttlAppendSyncLog(clean);
}

void notify(const TtlSyncCallbacks& callbacks, TtlSyncPhase phase, int index, int total, const std::string& title,
            const TtlFetchCard* card) {
  if (callbacks.onStatus == nullptr) return;
  TtlSyncStatus status;
  status.phase = phase;
  status.index = index;
  status.total = total;
  status.title = title;
  if (card != nullptr) status.card = *card;
  callbacks.onStatus(status, callbacks.ctx);
}

bool stopRequested(const TtlSyncCallbacks& callbacks) { return callbacks.cancel != nullptr && *callbacks.cancel; }

void pump(const TtlSyncCallbacks& callbacks) {
  if (callbacks.pump != nullptr) callbacks.pump(callbacks.ctx);
}

bool heapReady() {
  return ESP.getFreeHeap() >= HttpDownloader::MIN_TLS_FREE_HEAP &&
         ESP.getMaxAllocHeap() >= HttpDownloader::MIN_TLS_MAX_ALLOC;
}

std::string heapHint() {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "free=%u max=%u", static_cast<unsigned>(ESP.getFreeHeap()),
                static_cast<unsigned>(ESP.getMaxAllocHeap()));
  return buf;
}

HeapGate gateOf(const TtlSyncCallbacks& callbacks) {
  HeapGate gate;
  gate.ctx = callbacks.ctx;
  gate.pump = callbacks.pump;
  gate.release = callbacks.releaseMemory;
  return gate;
}

bool releaseCaches(const HeapGate& gate, const std::string& label) {
  if (gate.release == nullptr) return false;
  gate.release(gate.ctx);
  logLine(label + " freed caches " + heapHint());
  return true;
}

bool releaseCaches(const TtlSyncCallbacks& callbacks, const std::string& label) {
  return releaseCaches(gateOf(callbacks), label);
}

namespace {

constexpr size_t kBlockSlack = 2048;  // the allocator's own headers, and the small strings that follow

bool settleHeap(const HeapGate& gate, bool (*ready)()) {
  if (ready()) return true;
  for (int i = 0; i < 6; ++i) {
    delay(200);
    if (gate.pump != nullptr) gate.pump(gate.ctx);
    if (ready()) return true;
  }
  return false;
}

}  // namespace

bool waitForHeapWith(const HeapGate& gate, bool (*ready)()) {
  if (settleHeap(gate, ready)) return true;
  logLine("Low memory " + heapHint());
  return releaseCaches(gate, "sync") && settleHeap(gate, ready);
}

bool waitForHeapWith(const TtlSyncCallbacks& callbacks, bool (*ready)()) {
  return waitForHeapWith(gateOf(callbacks), ready);
}

bool waitForHeap(const TtlSyncCallbacks& callbacks) { return waitForHeapWith(callbacks, heapReady); }

bool prepareHeap(const HeapGate& gate, bool (*ready)(), const std::string& label) {
  releaseCaches(gate, label);
  if (settleHeap(gate, ready)) return true;
  logLine(label + " low memory " + heapHint());
  return false;
}

bool blockFits(const HeapGate& gate, const size_t bytes, const std::string& label) {
  if (ESP.getMaxAllocHeap() >= bytes + kBlockSlack) return true;
  releaseCaches(gate, label);
  if (ESP.getMaxAllocHeap() >= bytes + kBlockSlack) return true;
  logLine(label + " low memory need=" + std::to_string(bytes) + " " + heapHint());
  return false;
}

namespace {
// Scratch file for a JSON list body. The body is spooled to the SD card while the TLS session is open, then read
// back in one exact allocation after the session is closed (23 Dec 2026 X4 crash, see fetchManifest).
constexpr const char* kManifestSpoolPath = "/TTL/System/In/manifest.tmp";
}  // namespace

ManifestFetch fetchManifest(const std::string& url, const std::string& token, std::string& payload, int& status,
                            size_t maxBytes) {
  // 23 Dec 2026: the X4 aborted (std::string growth -> operator new -> bad_alloc, exceptions off) while the
  // /api/sync/manifest body (38 books, ~13 KB) was appended chunk by chunk into payload. Doubling growth briefly
  // needs the old and the new block together, and the largest free block at that sync's start was only 31 KB with
  // the TLS buffers live. Spooling the body to SD keeps the heap flat during TLS; afterwards the payload is one
  // resize to the exact size, probed first so a fragmented heap fails softly instead of aborting.
  payload.clear();
  status = 0;
  bool overflow = false;
  bool writeFailed = false;
  size_t written = 0;
  ttl::ttlEnsureSystemFolders();
  Storage.remove(kManifestSpoolPath);
  HalFile spool;
  if (!Storage.openFileForWrite("TTL", kManifestSpoolPath, spool)) {
    logLine("manifest spool open failed");
    return ManifestFetch::Failed;
  }
  HttpDownloader::FetchOptions options;
  options.bearer = token;
  options.accept = "application/json";
  options.captureErrorBody = true;
  options.statusOut = &status;
  options.headers.emplace_back("X-Firmware-Version", ttl::kVersionNumber);
  const bool httpOk = HttpDownloader::fetchUrl(
      url,
      [&](const uint8_t* data, size_t len) {
        if (written + len > maxBytes) {
          overflow = true;
          return false;
        }
        if (spool.write(data, len) != len) {
          writeFailed = true;
          return false;
        }
        written += len;
        return true;
      },
      options);
  spool.close();
  ManifestFetch result = ManifestFetch::Ok;
  if (overflow || writeFailed) {
    result = ManifestFetch::Failed;
  } else if (status == 401) {
    result = ManifestFetch::Unauthorized;
  } else if (!httpOk) {
    result = ManifestFetch::Failed;
  } else if (written == 0 || !Storage.readFileToString("TTL", kManifestSpoolPath, maxBytes, payload)) {
    logLine("manifest read failed bytes=" + std::to_string(written) + " " + heapHint());
    result = ManifestFetch::Failed;
  }
  Storage.remove(kManifestSpoolPath);
  if (result != ManifestFetch::Ok) payload.clear();
  return result;
}

}  // namespace ttlsync
