// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSyncSession.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <string>
#include <vector>

#include "network/HttpDownloader.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSyncStore.h"

namespace {

void logLine(const std::string& message) {
  std::string clean = message;
  std::replace_if(clean.begin(), clean.end(), [](const char c) { return c == '\n' || c == '\r'; }, ' ');
  ttlAppendSyncLog(clean);
}

void notify(const TtlSyncCallbacks& callbacks, TtlSyncPhase phase, int index, int total, const std::string& title) {
  if (callbacks.onStatus == nullptr) return;
  TtlSyncStatus status;
  status.phase = phase;
  status.index = index;
  status.total = total;
  status.title = title;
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

bool existingSize(const std::string& path, bool& exists, uint64_t& size) {
  exists = false;
  size = 0;
  if (!Storage.exists(path.c_str())) return true;
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return false;
  size = file.fileSize64();
  exists = true;
  file.close();
  return true;
}

TtlSyncRunResult finish(bool ok, bool cancelled, int saved, int skipped, int failed, const std::string& message) {
  logLine(cancelled ? "cancelled" : message);
  TtlSyncRunResult result;
  result.ok = ok;
  result.cancelled = cancelled;
  result.saved = saved;
  result.skipped = skipped;
  result.failed = failed;
  result.message = message;
  return result;
}

enum class ManifestFetch { Ok, Unauthorized, Failed };

ManifestFetch fetchManifest(const std::string& url, const std::string& token, std::string& payload, int& status) {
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
        if (payload.size() + len > ttl::kMaxManifestBytes) {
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

// Deletes news-*.epub files in the news folder that are not in keep.
int pruneNews(const std::vector<std::string>& keep) {
  auto dir = Storage.open(ttl::kNewsDirectory);
  if (!dir || !dir.isDirectory()) return 0;
  std::vector<std::string> stale;
  char name[128];
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (file.isDirectory()) continue;
    file.getName(name, sizeof(name));
    const std::string entry(name);
    if (!ttl::ttlIsNewsFilename(entry)) continue;
    if (std::find(keep.begin(), keep.end(), entry) == keep.end()) stale.push_back(entry);
  }
  dir.close();
  int removed = 0;
  for (const std::string& entry : stale) {
    const std::string path = std::string(ttl::kNewsDirectory) + "/" + entry;
    if (Storage.remove(path.c_str())) ++removed;
  }
  return removed;
}

struct SyncTarget {
  std::string manifestUrl;
  const char* directory = ttl::kBookDirectory;
  bool news = false;
};

TtlSyncRunResult runManifestSync(const SyncTarget& target, const TtlSyncCallbacks& callbacks);

}  // namespace

TtlSyncRunResult ttlRunSync(const TtlSyncCallbacks& callbacks) {
  SyncTarget target;
  target.manifestUrl = ttl::ttlManifestUrl(TTL_STORE.serverUrl());
  return runManifestSync(target, callbacks);
}

TtlSyncRunResult ttlRunNewsSync(const TtlSyncCallbacks& callbacks) {
  SyncTarget target;
  target.manifestUrl = ttl::ttlNewsManifestUrl(TTL_STORE.serverUrl());
  target.directory = ttl::kNewsDirectory;
  target.news = true;
  return runManifestSync(target, callbacks);
}

namespace {

TtlSyncRunResult runManifestSync(const SyncTarget& target, const TtlSyncCallbacks& callbacks) {
  logLine(target.news ? "news start" : "start");
  if (!heapReady()) return finish(false, false, 0, 0, 0, "Low memory");

  std::string token = TTL_STORE.token();
  if (token.empty()) return finish(false, false, 0, 0, 0, "Pair with code");

  notify(callbacks, TtlSyncPhase::Manifest, 0, 0, "");
  if (!heapReady()) return finish(false, false, 0, 0, 0, "Low memory");

  std::string payload;
  int status = 0;
  const ManifestFetch fetched = fetchManifest(target.manifestUrl, token, payload, status);
  if (fetched == ManifestFetch::Unauthorized) {
    TTL_STORE.setToken("");
    if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
    return finish(false, false, 0, 0, 0, "Pair with code");
  }
  if (fetched != ManifestFetch::Ok) {
    return finish(false, false, 0, 0, 0, ttl::ttlSyncErrorText(status, "", ""));
  }

  std::vector<ttl::TtlBook> books;
  std::string parseError;
  if (!ttl::ttlParseManifest(payload, books, parseError)) {
    payload.clear();
    return finish(false, false, 0, 0, 0, parseError.empty() ? "Bad book list" : parseError);
  }
  payload.clear();
  logLine("manifest " + std::to_string(books.size()));
  if (target.news && books.size() > ttl::kMaxNewsArticles) books.resize(ttl::kMaxNewsArticles);
  if (books.empty()) {
    TtlSyncRunResult empty = finish(true, false, 0, 0, 0, target.news ? "No articles yet" : "No books");
    if (target.news) empty.removed = pruneNews({});
    return empty;
  }

  if (!Storage.exists(ttl::kBookDirectory) && !Storage.mkdir(ttl::kBookDirectory))
    return finish(false, false, 0, 0, 0, "SD error");
  if (target.news && !Storage.exists(ttl::kNewsDirectory) && !Storage.mkdir(ttl::kNewsDirectory))
    return finish(false, false, 0, 0, 0, "SD error");

  std::vector<TtlSyncItem> items;
  std::vector<std::string> keep;

  int saved = 0;
  int skipped = 0;
  int failed = 0;
  const int total = static_cast<int>(books.size());
  for (int i = 0; i < total; ++i) {
    pump(callbacks);
    if (stopRequested(callbacks)) return finish(false, true, saved, skipped, failed, "Cancelled");
    if (!heapReady()) return finish(false, false, saved, skipped, failed, "Low memory");

    const ttl::TtlBook& book = books[static_cast<size_t>(i)];
    const std::string label = ttl::ttlBookLabel(book);
    const std::string fileName = ttl::ttlSanitizeFilename(book.filename, book.id);
    const std::string dest = std::string(target.directory) + "/" + fileName;
    if (target.news) keep.push_back(fileName);
    bool exists = false;
    uint64_t size = 0;
    if (!existingSize(dest, exists, size)) {
      ++failed;
      logLine("error " + label);
      continue;
    }
    if (ttl::ttlPlanDownload(exists, size, book.hasFileSize, book.fileSize) == ttl::TtlBookAction::Skip) {
      ++skipped;
      logLine("skip " + label);
      if (target.news) items.push_back(TtlSyncItem{book.title, book.author, dest});
      continue;
    }

    std::string url;
    std::string urlError;
    if (!ttl::ttlBookDownloadUrl(TTL_STORE.serverUrl(), book, url, urlError)) {
      ++failed;
      logLine("error " + label);
      continue;
    }

    notify(callbacks, TtlSyncPhase::Download, i + 1, total, label);
    if (callbacks.onProgress != nullptr) {
      const size_t expected = book.hasFileSize ? static_cast<size_t>(book.fileSize) : 0;
      callbacks.onProgress(0, expected, callbacks.ctx);
    }

    std::vector<HttpDownloader::Header> headers;
    headers.emplace_back("Authorization", "Bearer " + token);
    const auto downloaded = HttpDownloader::downloadToFile(
        url, dest,
        [&](size_t got, size_t expected) {
          if (callbacks.onProgress != nullptr) callbacks.onProgress(got, expected, callbacks.ctx);
          pump(callbacks);
        },
        callbacks.cancel, "", "", headers, false);

    if (downloaded == HttpDownloader::ABORTED || stopRequested(callbacks)) {
      return finish(false, true, saved, skipped, failed, "Cancelled");
    }
    if (downloaded == HttpDownloader::UNAUTHORIZED) {
      TTL_STORE.setToken("");
      if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
      ++failed;
      logLine("error " + label);
      return finish(false, false, saved, skipped, failed, "Pair with code");
    }
    if (downloaded != HttpDownloader::OK) {
      ++failed;
      logLine("error " + label);
      continue;
    }

    bool wrote = false;
    uint64_t written = 0;
    if (!existingSize(dest, wrote, written) || !wrote || (book.hasFileSize && written != book.fileSize)) {
      Storage.remove(dest.c_str());
      ++failed;
      logLine("error " + label);
      continue;
    }
    ++saved;
    logLine("saved " + label);
    items.push_back(TtlSyncItem{book.title, book.author, dest});
  }

  const int removed = target.news ? pruneNews(keep) : 0;
  std::string summary = ttl::ttlSyncSummary(saved, skipped, failed);
  if (target.news) summary = std::to_string(items.size()) + " articles, " + std::to_string(saved) + " new";
  const bool ok = failed == 0;
  TtlSyncRunResult result = finish(ok, false, saved, skipped, failed, summary);
  result.removed = removed;
  result.items = std::move(items);
  return result;
}

}  // namespace
