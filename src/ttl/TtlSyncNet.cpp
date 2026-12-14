// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSyncNet.h"

#include <Arduino.h>

#include <algorithm>
#include <cstdio>

#include "network/HttpDownloader.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"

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

bool releaseCaches(const TtlSyncCallbacks& callbacks, const std::string& label) {
  if (callbacks.releaseMemory == nullptr) return false;
  callbacks.releaseMemory(callbacks.ctx);
  logLine(label + " freed caches " + heapHint());
  return true;
}

namespace {

bool settleHeap(const TtlSyncCallbacks& callbacks, bool (*ready)()) {
  if (ready()) return true;
  for (int i = 0; i < 6; ++i) {
    delay(200);
    pump(callbacks);
    if (ready()) return true;
  }
  return false;
}

}  // namespace

bool waitForHeapWith(const TtlSyncCallbacks& callbacks, bool (*ready)()) {
  if (settleHeap(callbacks, ready)) return true;
  logLine("Low memory " + heapHint());
  return releaseCaches(callbacks, "sync") && settleHeap(callbacks, ready);
}

bool waitForHeap(const TtlSyncCallbacks& callbacks) { return waitForHeapWith(callbacks, heapReady); }

ManifestFetch fetchManifest(const std::string& url, const std::string& token, std::string& payload, int& status,
                            size_t maxBytes) {
  payload.clear();
  status = 0;
  bool overflow = false;
  HttpDownloader::FetchOptions options;
  options.bearer = token;
  options.accept = "application/json";
  options.captureErrorBody = true;
  options.statusOut = &status;
  options.headers.emplace_back("X-Firmware-Version", ttl::kVersionNumber);
  const bool httpOk = HttpDownloader::fetchUrl(
      url,
      [&](const uint8_t* data, size_t len) {
        if (payload.size() + len > maxBytes) {
          overflow = true;
          return false;
        }
        payload.append(reinterpret_cast<const char*>(data), len);
        return true;
      },
      options);
  if (overflow) return ManifestFetch::Failed;
  if (status == 401) return ManifestFetch::Unauthorized;
  if (!httpOk) return ManifestFetch::Failed;
  return ManifestFetch::Ok;
}

}  // namespace ttlsync
