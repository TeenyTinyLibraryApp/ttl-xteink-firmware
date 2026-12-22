// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSyncSession.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <common/FsApiConstants.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "apps/AppPrefs.h"
#include "network/HttpDownloader.h"
#include "tta/TtaAppHook.h"
#include "tta/TtaFetchPlan.h"
#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "ttl/TtlAppSync.h"
#include "ttl/TtlReadingState.h"
#include "ttl/TtlReadingStateCore.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSyncNet.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"
#include "util/BookRelocate.h"

namespace {

using namespace ttlsync;

constexpr size_t kFetchLineCap = 1536;

// Fetch-run floor (kFetchMinFreeHeap): lower than the shared TLS floor that OTA and book sync keep.
bool fetchHeapReady() { return ttl::ttlFetchHeapReady(ESP.getFreeHeap(), ESP.getMaxAllocHeap()); }

// Waits for the fetch floor, freeing the screen's SD font caches once if it is still short.
bool waitForFetchHeap(const TtlSyncCallbacks& callbacks) { return waitForHeapWith(callbacks, fetchHeapReady); }

// Skip current item (sync UI). abortFlag is what the running download watches: Cancel or a pending Skip.
bool abortFlag = false;

bool skipWanted(const TtlSyncCallbacks& callbacks) { return callbacks.skip != nullptr && *callbacks.skip; }

// Takes a pending Skip (once); a Cancel wins and drops it.
bool takeSkip(const TtlSyncCallbacks& callbacks) {
  if (callbacks.skip == nullptr) return false;
  const bool skip = *callbacks.skip && !stopRequested(callbacks);
  *callbacks.skip = false;
  return skip;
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

bool readLine(HalFile& file, char* line, size_t cap) {
  if (cap == 0) return false;
  size_t n = 0;
  bool any = false;
  while (file.available() > 0) {
    const int ch = file.read();
    if (ch < 0) break;
    any = true;
    if (ch == '\n') break;
    if (ch == '\r') continue;
    if (n + 1 < cap) line[n++] = static_cast<char>(ch);
  }
  line[n] = '\0';
  return any;
}

TtlSyncRunResult runBookSync(const TtlSyncCallbacks& callbacks);

}  // namespace

TtlSyncRunResult ttlRunSync(const TtlSyncCallbacks& callbacks) {
  TtlSyncRunResult result = runBookSync(callbacks);
#if TTA_ENABLED
  const std::string token = TTL_STORE.token();  // empty after a 401 or before pairing: nothing to sync
  if (result.cancelled || token.empty()) return result;
  const TtlAppSyncResult apps = ttlRunAppSync(callbacks, token);
  if (apps.unauthorized) {
    TTL_STORE.setToken("");
    if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
    result.ok = false;
    result.message = "Pair with code";
    return result;
  }
  result.cancelled = apps.cancelled;
  result.failed += apps.failed;
  result.ok = result.ok && apps.failed == 0 && !apps.cancelled;
  if (!apps.message.empty()) result.message += (result.message.empty() ? "" : ", ") + apps.message;
  if (apps.failed > 0) result.message += (result.message.empty() ? "" : ", ") + std::string("app error");

  // Run each enabled "net.fetch" app (News, Blogs, etc.) sequentially in the same Wi-Fi session.
  if (!result.cancelled && !TTL_STORE.token().empty()) {
    const std::vector<tta::AppEntry> installed = tta::scanApps();
    std::vector<apps::FetchAppCandidate> candidates(installed.size());
    std::transform(installed.begin(), installed.end(), candidates.begin(),
                   [](const tta::AppEntry& entry) { return apps::FetchAppCandidate{entry.id, entry.canFetch}; });
    const std::vector<std::string> fetchIds = apps::oneSyncFetchApps(candidates, apps::loadPrefs());
    int fetchSaved = 0;
    int fetchFailed = 0;
    for (const std::string& appId : fetchIds) {
      if (stopRequested(callbacks)) {
        result.cancelled = true;
        result.ok = false;
        break;
      }
      if (TTL_STORE.token().empty()) {
        result.ok = false;
        result.message = "Pair with code";
        return result;
      }
      const TtlSyncRunResult appRes =
          ttlRunAppFetch(appId, callbacks, /*runStage0=*/true, /*allowRetrySchedule=*/false);
      fetchSaved += appRes.saved;
      result.removed += appRes.removed;
      if (TTL_STORE.token().empty()) {
        result.ok = false;
        result.message = "Pair with code";
        return result;
      }
      if (appRes.cancelled) {
        result.cancelled = true;
        result.ok = false;
        break;
      }
      if (!appRes.ok) {
        ++fetchFailed;
        result.failed += std::max(1, appRes.failed);
        result.ok = false;
      }
    }
    if (fetchSaved > 0) {
      result.message += (result.message.empty() ? "" : ", ") + std::to_string(fetchSaved) + " new";
    }
    if (fetchFailed > 0) {
      result.message += (result.message.empty() ? "" : ", ") + std::to_string(fetchFailed) + " feed error";
    }
  }
#endif
  // Cross-device reading stats and Continue Reading, once per run while the token is still good.
  if (!result.cancelled && !TTL_STORE.token().empty()) ttlSyncReadingState(callbacks);
  return result;
}

#if TTA_ENABLED
namespace {

struct FetchRun {
  std::string appId;
  std::string token;
  std::string heading;
  int saved = 0;
  int skipped = 0;
  int failed = 0;
  int removed = 0;
  uint32_t bytes = 0;
  bool unpaired = false;
};

std::string serverBase() {
  std::string base = TTL_STORE.serverUrl();
  while (!base.empty() && base.back() == '/') base.pop_back();
  return base;
}

bool startsWithBm(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return false;
  uint8_t magic[2] = {0, 0};
  const bool ok = file.read(magic, 2) == 2 && magic[0] == 'B' && magic[1] == 'M';
  file.close();
  return ok;
}

// One G line into In/<name> through In/<name>.tmp: streamed (never whole in RAM), stopped past its
// max bytes, kept only when complete. Returns the result word for Out/_fetched.tsv.
const char* fetchOne(FetchRun& run, const tta::FetchLine& line, const TtlSyncCallbacks& callbacks,
                     tta::FetchStatus& status) {
  const std::string dest = tta::appPath(run.appId, "In", line.name);
  bool exists = false;
  uint64_t size = 0;
  if (!existingSize(dest, exists, size)) return "error";
  if (!line.always && ttl::ttlPlanDownload(exists, size, line.expect > 0, line.expect) == ttl::TtlBookAction::Skip) {
    return "skip";
  }
  if (line.expect > line.maxBytes || run.bytes + line.expect > tta::kMaxFetchRunBytes) return "too big";
  if (!waitForFetchHeap(callbacks)) {
    status = tta::kFetchLowMemory;
    return "low memory";
  }
  const std::string tmp = dest + ".tmp";
  Storage.remove(tmp.c_str());
  bool stop = false;
  bool tooBig = false;
  abortFlag = false;
  std::vector<HttpDownloader::Header> headers;
  headers.emplace_back("Authorization", "Bearer " + run.token);
  const auto downloaded = HttpDownloader::downloadToFile(
      serverBase() + line.path, tmp,
      [&](const size_t got, const size_t expected) {
        if (callbacks.onProgress != nullptr) callbacks.onProgress(got, expected, callbacks.ctx);
        pump(callbacks);
        if (got > line.maxBytes) tooBig = true;
        abortFlag = stopRequested(callbacks) || skipWanted(callbacks);
        stop = tooBig || abortFlag;
        abortFlag = stop;
      },
      &abortFlag, "", "", headers, false);
  bool wrote = false;
  uint64_t written = 0;
  const bool fits = downloaded == HttpDownloader::OK && existingSize(tmp, wrote, written) && wrote &&
                    written <= line.maxBytes && (line.expect == 0 || written == line.expect) &&
                    (!line.bmp || startsWithBm(tmp));
  if (!fits || !Storage.replaceFile(tmp.c_str(), dest.c_str())) {
    Storage.remove(tmp.c_str());
    if (tooBig) return "too big";
    if (downloaded == HttpDownloader::ABORTED || abortFlag || stopRequested(callbacks)) {
      if (!stopRequested(callbacks) && takeSkip(callbacks)) return "skipped";
      status = tta::kFetchCancelled;
      return "cancelled";
    }
    if (downloaded == HttpDownloader::UNAUTHORIZED) {
      TTL_STORE.setToken("");
      if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
      run.unpaired = true;
      status = tta::kFetchFailed;
      return "unauthorized";
    }
    return "error";
  }
  run.bytes += static_cast<uint32_t>(written);
  takeSkip(callbacks);
  return "ok";
}

// After a complete queue: In/ files matching a P prefix that no G line named.
int pruneIn(const std::string& appId, const std::vector<std::string>& prefixes, const std::vector<std::string>& keep) {
  if (prefixes.empty()) return 0;
  std::vector<std::string> doomed;
  auto dir = Storage.open(tta::appPath(appId, "In").c_str());
  if (!dir || !dir.isDirectory()) return 0;
  char name[64];
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (file.isDirectory()) continue;
    file.getName(name, sizeof(name));
    if (tta::fetchPrunes(name, prefixes, keep)) doomed.emplace_back(name);
  }
  dir.close();
  int removed = 0;
  for (const auto& entry : doomed) {
    if (Storage.remove(tta::appPath(appId, "In", entry).c_str())) {
      ++removed;
      logLine("removed " + entry);
    }
  }
  return removed;
}

// Runs Out/_fetch.tsv once: a first pass counts cards and collects names, the second downloads.
tta::FetchStatus runQueue(FetchRun& run, const TtlSyncCallbacks& callbacks) {
  const std::string queuePath = tta::appPath(run.appId, "Out", tta::kFetchQueueFile);
  const std::string inDir = tta::appPath(run.appId, "In");
  if (!Storage.exists(inDir.c_str()) && !Storage.mkdir(inDir.c_str())) return tta::kFetchFailed;
  std::vector<std::string> keep;
  std::vector<std::string> prefixes;
  int total = 0;
  char line[kFetchLineCap];
  tta::FetchLine item;
  HalFile file;
  if (!Storage.openFileForRead("TTL", queuePath.c_str(), file)) return tta::kFetchFailed;
  for (int n = 0; n < tta::kMaxFetchLines && readLine(file, line, sizeof(line));) {
    if (!tta::parseFetchLine(line, item)) continue;
    ++n;
    if (item.kind == 'P') prefixes.push_back(item.name);
    if (item.kind == 'T') run.heading = item.name;
    if (item.kind != 'G') continue;
    keep.push_back(item.name);
    if (item.hasCard()) ++total;
  }
  file.close();
  if (!Storage.openFileForRead("TTL", queuePath.c_str(), file)) return tta::kFetchFailed;
  std::string results;
  tta::FetchStatus status = tta::kFetchComplete;
  int index = 0;
  for (int n = 0; n < tta::kMaxFetchLines && status == tta::kFetchComplete && readLine(file, line, sizeof(line));) {
    if (!tta::parseFetchLine(line, item)) continue;
    ++n;
    if (item.kind != 'G') continue;
    pump(callbacks);
    if (stopRequested(callbacks)) {
      status = tta::kFetchCancelled;
      break;
    }
    if (takeSkip(callbacks)) {  // Skip pressed between two items: the item about to start
      ++run.skipped;
      results += item.name + "\tskipped\n";
      continue;
    }
    const std::string label = item.hasCard() ? tta::fetchTitle(item) : item.name;
    if (item.hasCard()) {
      const TtlFetchCard card{
          run.heading, item.caption, item.logo.empty() ? std::string() : tta::appPath(run.appId, "In", item.logo),
          item.lang,   item.before,  item.big,
          item.after};
      notify(callbacks, TtlSyncPhase::Download, ++index, total, label, &card);
      if (callbacks.onProgress != nullptr) callbacks.onProgress(0, static_cast<size_t>(item.expect), callbacks.ctx);
    }
    const std::string outcome = fetchOne(run, item, callbacks, status);
    if (outcome == "ok") {
      ++run.saved;
      logLine("saved " + label);
    } else if (outcome == "skip" || outcome == "skipped") {
      ++run.skipped;
      logLine("skip " + label);
    } else if (outcome == "low memory") {
      logLine("Low memory " + heapHint());
    } else if (outcome != "cancelled") {
      ++run.failed;
      logLine("error " + label + " (" + outcome + ")");
    }
    results += item.name + "\t" + outcome + "\n";
  }
  file.close();
  if (status == tta::kFetchComplete) run.removed += pruneIn(run.appId, prefixes, keep);
  HalFile out =
      Storage.open(tta::appPath(run.appId, "Out", tta::kFetchResultFile).c_str(), O_WRONLY | O_CREAT | O_TRUNC);
  if (out) {
    out.write(reinterpret_cast<const uint8_t*>(results.data()), results.size());
    out.close();
  }
  return status;
}

}  // namespace

TtlSyncRunResult ttlRunAppFetch(const std::string& appId, const TtlSyncCallbacks& callbacks, const bool runStage0,
                                const bool allowRetrySchedule) {
  logLine("fetch " + appId + " start " + heapHint());
  releaseCaches(callbacks, "fetch " + appId);  // the largest blocks for TLS before the heap fragments
  FetchRun run;
  run.appId = appId;
  run.token = TTL_STORE.token();
  if (run.token.empty()) return finish(false, false, 0, 0, 0, "Pair with code");
  if (runStage0) {
    int32_t next = 0;
    std::string error;
    const int32_t args[2] = {0, tta::kFetchComplete};
    bool hooked = tta::runAppHook(appId, "tta_on_fetch", args, 2, next, error);
    if (!hooked && error == tta::kHookNoMemory && releaseCaches(callbacks, "fetch " + appId)) {
      error.clear();
      hooked = tta::runAppHook(appId, "tta_on_fetch", args, 2, next, error);
    }
    if (!hooked) {
      logLine("fetch " + appId + " stage 0: " + error + " " + heapHint());
      return finish(false, false, 0, 0, 1, error == tta::kHookNoMemory ? "Low memory" : "App error");
    }
    if ((next & tta::kFetchRun) == 0) {
      logLine("fetch " + appId + " nothing to fetch");
      return finish(true, false, 0, 0, 0, "Nothing new");
    }
    if (tta::fetchScript(next) != 0 && callbacks.applyScript)
      callbacks.applyScript(callbacks.ctx, tta::fetchScript(next));
  }
  notify(callbacks, TtlSyncPhase::Manifest, 0, 0, "");
  tta::FetchStatus status = runQueue(run, callbacks);
  logLine("fetch " + appId + " stage 0 done " + heapHint());
  bool appFailed = false;
  bool deferred = false;
  for (int32_t stage = 1; stage < tta::kMaxFetchStages && !run.unpaired; ++stage) {
    int32_t next = 0;
    std::string error;
    const int32_t args[2] = {stage, status};
    logLine("fetch " + appId + " stage " + std::to_string(stage) + " " + heapHint());
    bool hooked = tta::runAppHook(appId, "tta_on_fetch", args, 2, next, error);
    if (!hooked && error == tta::kHookNoMemory && releaseCaches(callbacks, "fetch " + appId)) {
      error.clear();
      hooked = tta::runAppHook(appId, "tta_on_fetch", args, 2, next, error);
    }
    if (!hooked) {
      logLine("fetch " + appId + " app: " + error + (error == tta::kHookNoMemory ? " (deferred) " + heapHint() : ""));
      if (error == tta::kHookNoMemory) {
        deferred = true;  // the app finishes its list when it opens, on a fresh heap
      } else {
        appFailed = true;
      }
      break;
    }
    if ((next & tta::kFetchRun) == 0 || status != tta::kFetchComplete) break;
    if (tta::fetchScript(next) != 0 && callbacks.applyScript)
      callbacks.applyScript(callbacks.ctx, tta::fetchScript(next));
    status = runQueue(run, callbacks);
    logLine("fetch " + appId + " stage " + std::to_string(stage) + " done " + heapHint());
  }
  if (allowRetrySchedule) {
    if (status == tta::kFetchLowMemory) {
      ttl::ttlRequestFetchRetry();
    } else if (status != tta::kFetchCancelled && !run.unpaired) {
      ttl::ttlResetFetchRetry();
    }
  }
  const auto done = [&run](const bool ok, const bool cancelled, const std::string& message) {
    TtlSyncRunResult result = finish(ok, cancelled, run.saved, run.skipped, run.failed, message);
    result.removed = run.removed;
    return result;
  };
  if (status == tta::kFetchCancelled) return done(false, true, "Cancelled");
  if (run.unpaired) return done(false, false, "Pair with code");
  if (status == tta::kFetchLowMemory) {
    return done(false, false, run.saved + run.skipped > 0 ? "Low memory — tap Deliver Now to finish" : "Low memory");
  }
  if (status == tta::kFetchFailed || appFailed) return done(false, false, appFailed ? "App error" : "SD error");
  // Failed articles are retried next run: a run that saved something (or only deferred the list) is a success.
  if (deferred) return done(true, false, "Saved — list builds on open");
  return done(run.failed == 0 || run.saved > 0, false,
              std::to_string(run.saved) + " new" + (run.failed > 0 ? ", some failed" : ""));
}
#else
TtlSyncRunResult ttlRunAppFetch(const std::string&, const TtlSyncCallbacks&, bool, bool) {
  return finish(false, false, 0, 0, 0, "No apps");
}
#endif

namespace {

// Immediate subdirectories of /TTL/Books (the on-device book folders).
std::vector<std::string> listBookFolders() {
  std::vector<std::string> folders;
  auto dir = Storage.open(ttl::kBooksDirectory);
  if (!dir || !dir.isDirectory()) return folders;
  char name[256];
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (!file.isDirectory()) continue;
    file.getName(name, sizeof(name));
    const std::string entry(name);
    if (!entry.empty() && entry[0] != '.') folders.push_back(entry);
  }
  dir.close();
  return folders;
}

bool dirIsEmpty(const std::string& path) {
  auto dir = Storage.open(path.c_str());
  if (!dir || !dir.isDirectory()) return false;
  auto first = dir.openNextFile();
  const bool empty = !first;
  if (first) first.close();
  dir.close();
  return empty;
}

// Removes empty folders directly under /TTL/Books (never /TTL/Books itself,
// /TTL, /TTL/News or /TTL/System). Returns how many were removed.
int pruneEmptyBookFolders() {
  int removed = 0;
  for (const auto& folder : listBookFolders()) {
    const std::string path = std::string(ttl::kBooksDirectory) + "/" + folder;
    if (!ttl::ttlIsPrunableBooksDir(path) || !dirIsEmpty(path)) continue;
    if (Storage.rmdir(path.c_str())) {
      ++removed;
      logLine("folder removed " + folder);
    }
  }
  return removed;
}

std::string parentDir(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  return slash == std::string::npos || slash == 0 ? std::string("/") : path.substr(0, slash);
}

bool ensureDir(const std::string& path) { return Storage.exists(path.c_str()) || Storage.mkdir(path.c_str()); }

// Marks the Library index dirty on every exit path once a book file changed.
struct LibraryDirtyGuard {
  bool changed = false;
  ~LibraryDirtyGuard() {
    if (changed) library::markLibraryIndexDirty();
  }
};

TtlSyncRunResult runBookSync(const TtlSyncCallbacks& callbacks) {
  // Sleep sync starts from Home with its SD font caches loaded: free them before the first TLS session and the
  // book list, not only after the heap runs short (17 Dec 2026 crash).
  if (!prepareHeap(gateOf(callbacks), heapReady, "start")) return finish(false, false, 0, 0, 0, "Low memory");

  std::string token = TTL_STORE.token();
  if (token.empty()) return finish(false, false, 0, 0, 0, "Pair with code");

  notify(callbacks, TtlSyncPhase::Manifest, 0, 0, "");
  if (!waitForHeap(callbacks)) return finish(false, false, 0, 0, 0, "Low memory " + heapHint());

  std::string payload;
  int status = 0;
  const ManifestFetch fetched =
      fetchManifest(ttl::ttlManifestUrl(TTL_STORE.serverUrl()), token, payload, status, ttl::kMaxManifestBytes);
  if (fetched == ManifestFetch::Unauthorized) {
    TTL_STORE.setToken("");
    if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
    return finish(false, false, 0, 0, 0, "Pair with code");
  }
  if (fetched != ManifestFetch::Ok) {
    return finish(false, false, 0, 0, 0, ttl::ttlSyncErrorText(status, "", ""));
  }

  // The parser reserves the whole list as one block: check it fits first, since a failed allocation aborts.
  if (!blockFits(gateOf(callbacks), ttl::ttlManifestBookCount(payload) * sizeof(ttl::TtlBook), "book list")) {
    return finish(false, false, 0, 0, 0, "Low memory");
  }
  std::vector<ttl::TtlBook> books;
  std::string parseError;
  if (!ttl::ttlParseManifest(payload, books, parseError)) {
    payload.clear();
    return finish(false, false, 0, 0, 0, parseError.empty() ? "Bad book list" : parseError);
  }
  payload.clear();
  payload.shrink_to_fit();
  logLine("manifest " + std::to_string(books.size()) + " " + heapHint());
  if (books.empty()) return finish(true, false, 0, 0, 0, "No books");

  if (!ensureDir(ttl::kBookDirectory) || !ensureDir(ttl::kBooksDirectory))
    return finish(false, false, 0, 0, 0, "SD error");

  std::vector<std::string> folders = listBookFolders();
  LibraryDirtyGuard libraryDirty;
  std::vector<TtlSyncItem> items;
  int moved = 0;
  int saved = 0;
  int skipped = 0;
  int failed = 0;
  bool lowMemory = false;
  const int total = static_cast<int>(books.size());
  for (int i = 0; i < total; ++i) {
    pump(callbacks);
    if (stopRequested(callbacks)) return finish(false, true, saved, skipped, failed, "Cancelled");
    const bool skipThis = takeSkip(callbacks);  // Skip pressed between two books

    const ttl::TtlBook& book = books[static_cast<size_t>(i)];
    const std::string label = ttl::ttlBookLabel(book);
    ttl::TtlBookProbe target;
    target.path = ttl::ttlBookDestPath(book);
    const std::string& dest = target.path;
    if (!existingSize(dest, target.exists, target.size)) {
      ++failed;
      logLine("error " + label);
      continue;
    }
    std::vector<ttl::TtlBookProbe> lookups;
    if (ttl::ttlPlanDownload(target.exists, target.size, book.hasFileSize, book.fileSize) != ttl::TtlBookAction::Skip) {
      for (const auto& path : ttl::ttlBookLookupPaths(book, folders)) {
        ttl::TtlBookProbe probe;
        probe.path = path;
        if (existingSize(path, probe.exists, probe.size) && probe.exists) lookups.push_back(std::move(probe));
      }
    }
    const ttl::TtlBookPlacement placement = ttl::ttlPlanBookPlacement(target, lookups, book.hasFileSize, book.fileSize);
    if (placement.action == ttl::TtlBookAction::Skip) {
      ++skipped;
      logLine("skip " + label);
      continue;
    }
    if (skipThis) {
      ++skipped;
      logLine("skipped by user " + label);
      continue;
    }

    // New folder (or first run on /TTL/Books): create it before move/download.
    const std::string destDir = parentDir(dest);
    if (!ensureDir(destDir)) {
      ++failed;
      logLine("error " + label);
      continue;
    }
    if (destDir != ttl::kBooksDirectory) {
      const std::string folderName = destDir.substr(std::string(ttl::kBooksDirectory).size() + 1);
      if (std::find(folders.begin(), folders.end(), folderName) == folders.end()) folders.push_back(folderName);
    }

    if (placement.action == ttl::TtlBookAction::Move) {
      // Already on the card (legacy /TTL or another folder): move it, keeping
      // progress, cache, bookmarks and recents. No re-download.
      if (relocateBookWithState(placement.from, dest)) {
        libraryDirty.changed = true;
        ++moved;
        ++skipped;
        logLine("moved " + label + " -> " + dest);
        continue;
      }
      logLine("move failed " + label);
    }

    std::string url;
    std::string urlError;
    if (!ttl::ttlBookDownloadUrl(TTL_STORE.serverUrl(), book, url, urlError)) {
      ++failed;
      logLine("error " + label);
      continue;
    }

    if (!waitForHeap(callbacks)) {
      lowMemory = true;
      logLine("Low memory " + heapHint());
      break;
    }

    notify(callbacks, TtlSyncPhase::Download, i + 1, total, label);
    if (callbacks.onProgress != nullptr) {
      const size_t expected = book.hasFileSize ? static_cast<size_t>(book.fileSize) : 0;
      callbacks.onProgress(0, expected, callbacks.ctx);
    }

    std::vector<HttpDownloader::Header> headers;
    headers.emplace_back("Authorization", "Bearer " + token);
    abortFlag = false;
    const auto downloaded = HttpDownloader::downloadToFile(
        url, dest,
        [&](size_t got, size_t expected) {
          if (callbacks.onProgress != nullptr) callbacks.onProgress(got, expected, callbacks.ctx);
          pump(callbacks);
          abortFlag = stopRequested(callbacks) || skipWanted(callbacks);
        },
        &abortFlag, "", "", headers, false);

    if (downloaded == HttpDownloader::ABORTED || abortFlag || stopRequested(callbacks)) {
      if (!stopRequested(callbacks) && takeSkip(callbacks)) {
        Storage.remove(dest.c_str());  // drop the partial file; it downloads again next sync
        ++skipped;
        logLine("skipped by user " + label);
        continue;
      }
      return finish(false, true, saved, skipped, failed, "Cancelled");
    }
    takeSkip(callbacks);  // a Skip pressed as the book finished does not carry over to the next one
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
    libraryDirty.changed = true;
    logLine("saved " + label);
    items.push_back(TtlSyncItem{book.title, book.author, dest});
  }

  // Folder renames/moves can leave empty directories behind. Sideloaded books
  // are never deleted: only empty folders under /TTL/Books go.
  if (!lowMemory && pruneEmptyBookFolders() > 0) libraryDirty.changed = true;
  if (moved > 0) logLine("moved " + std::to_string(moved));

  std::string summary = ttl::ttlSyncSummary(saved, skipped, failed);
  if (lowMemory) summary = "Low memory";
  const bool ok = failed == 0 && !lowMemory;
  TtlSyncRunResult result = finish(ok, false, saved, skipped, failed, summary);
  result.items = std::move(items);
  return result;
}

}  // namespace
