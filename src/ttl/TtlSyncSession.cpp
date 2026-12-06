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
#include "network/HttpDownloader.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSyncStore.h"
#include "ttl/TtlSystemFiles.h"
#include "util/BookRelocate.h"

namespace {

constexpr size_t kNewsLineCap = 1024;
constexpr char kNewsManifestTmp[] = "/TTL/System/In/news-manifest.tmp";
constexpr char kNewsIndexTmp[] = "/TTL/System/In/news-index.tmp";

void logLine(const std::string& message) {
  std::string clean = message;
  std::replace_if(clean.begin(), clean.end(), [](const char c) { return c == '\n' || c == '\r'; }, ' ');
  ttlAppendSyncLog(clean);
}

void notify(const TtlSyncCallbacks& callbacks, TtlSyncPhase phase, int index, int total, const std::string& title,
            const char* source = "", const char* lang = "", const char* logoId = "") {
  if (callbacks.onStatus == nullptr) return;
  TtlSyncStatus status;
  status.phase = phase;
  status.index = index;
  status.total = total;
  status.title = title;
  status.source = source != nullptr ? source : "";
  status.lang = lang != nullptr ? lang : "";
  status.logoId = logoId != nullptr ? logoId : "";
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

bool waitForHeap(const TtlSyncCallbacks& callbacks) {
  if (heapReady()) return true;
  for (int i = 0; i < 6; ++i) {
    delay(200);
    pump(callbacks);
    if (heapReady()) return true;
  }
  return false;
}

// News-only floor (kNewsMinFreeHeap): lower than the shared TLS floor that OTA and book sync keep.
bool newsHeapReady() { return ttl::ttlNewsHeapReady(ESP.getFreeHeap(), ESP.getMaxAllocHeap()); }

// Waits for the news floor; if it is still short, asks the screen to drop its SD font caches and
// checks again before giving up.
bool settleNewsHeap(const TtlSyncCallbacks& callbacks) {
  if (newsHeapReady()) return true;
  for (int i = 0; i < 6; ++i) {
    delay(200);
    pump(callbacks);
    if (newsHeapReady()) return true;
  }
  return false;
}

bool waitForNewsHeap(const TtlSyncCallbacks& callbacks) {
  if (settleNewsHeap(callbacks)) return true;
  if (callbacks.releaseMemory == nullptr) return false;
  logLine("Low memory " + heapHint() + ", freeing caches");
  callbacks.releaseMemory(callbacks.ctx);
  return settleNewsHeap(callbacks);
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

bool parseNewsTsvLine(const char* line, char* id, size_t idCap, char* source, size_t sourceCap, char* section,
                      size_t sectionCap, uint64_t& fileSize, bool& hasFileSize, char* title, size_t titleCap,
                      char* lang = nullptr, size_t langCap = 0, char* logo = nullptr, size_t logoCap = 0) {
  if (lang != nullptr && langCap) lang[0] = '\0';
  if (logo != nullptr && logoCap) logo[0] = '\0';
  if (idCap) id[0] = '\0';
  if (sourceCap) source[0] = '\0';
  if (sectionCap) section[0] = '\0';
  if (titleCap) title[0] = '\0';
  fileSize = 0;
  hasFileSize = false;
  if (line == nullptr || line[0] == '\0' || line[0] == '#') return false;
  // v0.7.10 portals append a 6th column (article language); older ones send 5.
  const char* fields[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
  size_t field = 0;
  const char* cursor = line;
  fields[0] = cursor;
  while (*cursor && field < 5) {
    if (*cursor == '\t') {
      field += 1;
      fields[field] = cursor + 1;
    }
    ++cursor;
  }
  if (field < 4 || fields[0] == nullptr) return false;

  auto copyField = [](char* dest, size_t cap, const char* start, const char* end) {
    if (dest == nullptr || cap == 0) return;
    size_t n = 0;
    if (start && end && end > start) {
      n = static_cast<size_t>(end - start);
      if (n >= cap) n = cap - 1;
      std::memcpy(dest, start, n);
    }
    dest[n] = '\0';
  };

  copyField(id, idCap, fields[0], fields[1] - 1);
  copyField(source, sourceCap, fields[1], fields[2] - 1);
  copyField(section, sectionCap, fields[2], fields[3] - 1);
  char sizeBuf[24];
  copyField(sizeBuf, sizeof(sizeBuf), fields[3], fields[4] - 1);
  const char* lineEnd = line + std::strlen(line);
  copyField(title, titleCap, fields[4], fields[5] != nullptr ? fields[5] - 1 : lineEnd);
  if (fields[5] != nullptr) {
    const char* langEnd = std::strchr(fields[5], '\t');
    copyField(lang, langCap, fields[5], langEnd != nullptr ? langEnd : lineEnd);
    // v0.7.13 portals append column 7: "<sourceId>:<logo code>" (empty when there is no logo).
    if (langEnd != nullptr) {
      const char* logoEnd = std::strchr(langEnd + 1, '\t');
      copyField(logo, logoCap, langEnd + 1, logoEnd != nullptr ? logoEnd : lineEnd);
    }
  }
  if (id[0] == '\0') return false;
  if (sizeBuf[0] != '\0') {
    char* stop = nullptr;
    const unsigned long parsed = std::strtoul(sizeBuf, &stop, 10);
    if (stop != sizeBuf && stop && *stop == '\0') {
      fileSize = parsed;
      hasFileSize = true;
    }
  }
  if (section[0] == '\0' && sectionCap > 3) {
    std::memcpy(section, "Top", 4);
  }
  return true;
}

int countNewsManifestLines(const char* path) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", path, file)) return 0;
  char line[kNewsLineCap];
  int count = 0;
  while (readLine(file, line, sizeof(line))) {
    if (line[0] == '\0' || line[0] == '#') continue;
    ++count;
  }
  file.close();
  return count;
}

ManifestFetch fetchNewsManifestToSd(const std::string& url, const std::string& token, int& status, bool& jsonBody) {
  status = 0;
  jsonBody = false;
  ttl::ttlEnsureSystemFolders();
  Storage.remove(kNewsManifestTmp);
  HalFile out;
  if (!Storage.openFileForWrite("TTL", kNewsManifestTmp, out)) return ManifestFetch::Failed;
  bool overflow = false;
  bool started = false;
  size_t written = 0;
  HttpDownloader::FetchOptions options;
  options.bearer = token;
  options.accept = "text/tab-separated-values, text/plain, application/json";
  options.captureErrorBody = true;
  options.statusOut = &status;
  options.headers.emplace_back("X-Firmware-Version", ttl::kVersionNumber);
  const bool httpOk = HttpDownloader::fetchUrl(
      url,
      [&](const uint8_t* data, size_t len) {
        if (len == 0) return true;
        if (!started) {
          started = true;
          size_t i = 0;
          while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) ++i;
          if (i < len && data[i] == '[') {
            jsonBody = true;
            return false;
          }
        }
        if (written + len > ttl::kMaxManifestBytes) {
          overflow = true;
          return false;
        }
        if (out.write(data, len) != len) {
          overflow = true;
          return false;
        }
        written += len;
        return true;
      },
      options);
  out.close();
  if (overflow || jsonBody || !httpOk) {
    Storage.remove(kNewsManifestTmp);
    if (status == 401) return ManifestFetch::Unauthorized;
    return ManifestFetch::Failed;
  }
  if (!Storage.replaceFile(kNewsManifestTmp, ttl::kNewsManifestPath)) {
    Storage.remove(kNewsManifestTmp);
    return ManifestFetch::Failed;
  }
  return ManifestFetch::Ok;
}

bool writeNewsIndexFromManifest() {
  ttl::ttlEnsureSystemFolders();
  HalFile manifest;
  if (!Storage.openFileForRead("TTL", ttl::kNewsManifestPath, manifest)) return false;
  HalFile out = Storage.open(kNewsIndexTmp, O_WRONLY | O_CREAT | O_TRUNC);
  if (!out) {
    manifest.close();
    return false;
  }
  char line[kNewsLineCap];
  char id[40], source[80], section[48], title[kNewsLineCap], lang[16];
  uint64_t fileSize = 0;
  bool hasFileSize = false;
  bool ok = true;
  while (ok && readLine(manifest, line, sizeof(line))) {
    if (!parseNewsTsvLine(line, id, sizeof(id), source, sizeof(source), section, sizeof(section), fileSize, hasFileSize,
                          title, sizeof(title), lang, sizeof(lang))) {
      continue;
    }
    const std::string fileName = std::string("news-") + id + ".epub";
    const std::string dest = std::string(ttl::kNewsDirectory) + "/" + fileName;
    if (!Storage.exists(dest.c_str())) continue;
    ttl::TtlNewsIndexEntry entry;
    entry.filename = fileName;
    entry.source = source[0] ? source : "News";
    entry.section = section[0] ? section : "Top";
    entry.title = title[0] ? title : fileName;
    entry.lang = lang;
    const std::string body = ttl::ttlFormatNewsIndexLine(entry);
    if (out.write(body.data(), body.size()) != body.size()) ok = false;
  }
  out.close();
  manifest.close();
  if (!ok) {
    Storage.remove(kNewsIndexTmp);
    return false;
  }
  if (!Storage.replaceFile(kNewsIndexTmp, ttl::kNewsIndexPath)) return false;
  if (Storage.exists(ttl::kLegacyNewsIndexPath)) Storage.remove(ttl::kLegacyNewsIndexPath);
  std::vector<ttl::TtlNewsIndexEntry> written;
  if (ttl::ttlLoadNewsIndex(written)) ttl::ttlPruneStoredNewsRead(written);
  return true;
}

bool manifestListsFilename(const char* filename) {
  HalFile manifest;
  if (!Storage.openFileForRead("TTL", ttl::kNewsManifestPath, manifest)) return false;
  char line[kNewsLineCap];
  char id[40], source[8], section[8], title[8];
  uint64_t fileSize = 0;
  bool hasFileSize = false;
  bool found = false;
  while (readLine(manifest, line, sizeof(line))) {
    if (!parseNewsTsvLine(line, id, sizeof(id), source, sizeof(source), section, sizeof(section), fileSize, hasFileSize,
                          title, sizeof(title))) {
      continue;
    }
    const std::string fileName = std::string("news-") + id + ".epub";
    if (fileName == filename) {
      found = true;
      break;
    }
  }
  manifest.close();
  return found;
}

// Filenames the news manifest lists, for dropping retention tombstones the portal no longer serves.
void pruneNewsExpiredAgainstManifest() {
  std::vector<std::string> expired;
  if (!ttl::ttlLoadNewsExpired(expired) || expired.empty()) return;
  std::vector<std::string> listed;
  HalFile manifest;
  if (!Storage.openFileForRead("TTL", ttl::kNewsManifestPath, manifest)) return;
  char line[kNewsLineCap];
  char id[40], source[8], section[8], title[8];
  uint64_t fileSize = 0;
  bool hasFileSize = false;
  while (readLine(manifest, line, sizeof(line))) {
    if (parseNewsTsvLine(line, id, sizeof(id), source, sizeof(source), section, sizeof(section), fileSize, hasFileSize,
                         title, sizeof(title))) {
      listed.push_back(std::string("news-") + id + ".epub");
    }
  }
  manifest.close();
  const auto kept = ttl::ttlKeepNewsExpiredListed(expired, listed);
  if (kept.size() != expired.size()) ttl::ttlSaveNewsExpired(kept);
}

int pruneNewsFromManifest() {
  auto dir = Storage.open(ttl::kNewsDirectory);
  if (!dir || !dir.isDirectory()) return 0;
  std::vector<std::string> stale;
  char name[128];
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (file.isDirectory()) continue;
    file.getName(name, sizeof(name));
    const std::string entry(name);
    if (!ttl::ttlIsNewsFilename(entry)) continue;
    if (!manifestListsFilename(entry.c_str())) stale.push_back(entry);
  }
  dir.close();
  int removed = 0;
  for (const std::string& entry : stale) {
    const std::string path = std::string(ttl::kNewsDirectory) + "/" + entry;
    if (Storage.remove(path.c_str())) ++removed;
  }
  return removed;
}

void collectNewsItems(std::vector<TtlSyncItem>& items) {
  items.clear();
  HalFile manifest;
  if (!Storage.openFileForRead("TTL", ttl::kNewsManifestPath, manifest)) return;
  char line[kNewsLineCap];
  char id[40], source[80], section[48], title[kNewsLineCap];
  uint64_t fileSize = 0;
  bool hasFileSize = false;
  while (readLine(manifest, line, sizeof(line))) {
    if (!parseNewsTsvLine(line, id, sizeof(id), source, sizeof(source), section, sizeof(section), fileSize, hasFileSize,
                          title, sizeof(title))) {
      continue;
    }
    const std::string fileName = std::string("news-") + id + ".epub";
    const std::string dest = std::string(ttl::kNewsDirectory) + "/" + fileName;
    if (!Storage.exists(dest.c_str())) continue;
    items.push_back(TtlSyncItem{title[0] ? title : fileName, source, dest});
  }
  manifest.close();
}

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

TtlSyncRunResult runBookSync(const TtlSyncCallbacks& callbacks);
TtlSyncRunResult runNewsSync(const TtlSyncCallbacks& callbacks);

}  // namespace

TtlSyncRunResult ttlRunSync(const TtlSyncCallbacks& callbacks) { return runBookSync(callbacks); }

TtlSyncRunResult ttlRunNewsSync(const TtlSyncCallbacks& callbacks) { return runNewsSync(callbacks); }

namespace {

// Source logos, after every article: one tiny 1-bit BMP per source from the portal, fetched only
// when the file is missing or its version code changed. Stops (keeping what it has) on low heap.
int downloadNewsLogos(const TtlSyncCallbacks& callbacks, const std::string& token) {
  HalFile manifest;
  if (!Storage.openFileForRead("TTL", ttl::kNewsManifestPath, manifest)) return 0;
  std::vector<ttl::TtlNewsLogoCode> wanted;
  char line[kNewsLineCap];
  char id[40], source[8], section[8], title[8], lang[8], logo[80];
  uint64_t fileSize = 0;
  bool hasFileSize = false;
  while (wanted.size() < ttl::kMaxNewsLogos && readLine(manifest, line, sizeof(line))) {
    if (!parseNewsTsvLine(line, id, sizeof(id), source, sizeof(source), section, sizeof(section), fileSize, hasFileSize,
                          title, sizeof(title), lang, sizeof(lang), logo, sizeof(logo))) {
      continue;
    }
    std::string logoId;
    std::string code;
    if (!ttl::ttlParseNewsLogoToken(logo, logoId, code)) continue;
    const bool known = std::any_of(wanted.begin(), wanted.end(),
                                   [&logoId](const ttl::TtlNewsLogoCode& entry) { return entry.sourceId == logoId; });
    if (!known) wanted.push_back(ttl::TtlNewsLogoCode{logoId, code});
  }
  manifest.close();
  if (wanted.empty() || !ttl::ttlEnsureNewsLogoFolder()) return 0;

  std::vector<ttl::TtlNewsLogoCode> saved = ttl::ttlLoadNewsLogoCodes();
  int fetched = 0;
  for (const auto& item : wanted) {
    if (stopRequested(callbacks)) break;
    const std::string path = ttl::ttlNewsLogoPath(item.sourceId);
    if (!ttl::ttlNewsLogoNeedsDownload(saved, item.sourceId, item.code, Storage.exists(path.c_str()))) continue;
    if (!newsHeapReady()) {
      logLine("logos skipped: low memory " + heapHint());
      break;
    }
    pump(callbacks);
    std::vector<HttpDownloader::Header> headers;
    headers.emplace_back("Authorization", "Bearer " + token);
    const auto downloaded =
        HttpDownloader::downloadToFile(ttl::ttlNewsLogoUrl(TTL_STORE.serverUrl(), item.sourceId, item.code), path,
                                       nullptr, callbacks.cancel, "", "", headers, false);
    bool valid = false;
    if (downloaded == HttpDownloader::OK) {
      HalFile file;
      if (Storage.openFileForRead("TTL", path.c_str(), file)) {
        uint8_t magic[2] = {0, 0};
        const uint64_t size = file.fileSize64();
        valid = file.read(magic, 2) == 2 && magic[0] == 'B' && magic[1] == 'M' && size <= 4096;
        file.close();
      }
    }
    if (!valid) {
      Storage.remove(path.c_str());
      logLine("logo error " + item.sourceId);
      if (downloaded == HttpDownloader::ABORTED || downloaded == HttpDownloader::UNAUTHORIZED) break;
      continue;
    }
    ttl::ttlSetNewsLogoCode(saved, item.sourceId, item.code);
    ++fetched;
  }
  if (fetched > 0) {
    ttl::ttlSaveNewsLogoCodes(saved);
    logLine("logos " + std::to_string(fetched));
  }
  return fetched;
}

TtlSyncRunResult runNewsSync(const TtlSyncCallbacks& callbacks) {
  logLine("news start " + heapHint());
  if (!waitForNewsHeap(callbacks)) {
    ttl::ttlRequestNewsRetry();
    return finish(false, false, 0, 0, 0, "Low memory " + heapHint());
  }

  std::string token = TTL_STORE.token();
  if (token.empty()) return finish(false, false, 0, 0, 0, "Pair with code");

  notify(callbacks, TtlSyncPhase::Manifest, 0, 0, "");
  if (!waitForNewsHeap(callbacks)) {
    ttl::ttlRequestNewsRetry();
    return finish(false, false, 0, 0, 0, "Low memory " + heapHint());
  }

  int status = 0;
  bool jsonBody = false;
  const ManifestFetch fetched =
      fetchNewsManifestToSd(ttl::ttlNewsManifestUrl(TTL_STORE.serverUrl()), token, status, jsonBody);
  if (fetched == ManifestFetch::Unauthorized) {
    TTL_STORE.setToken("");
    if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
    return finish(false, false, 0, 0, 0, "Pair with code");
  }
  if (jsonBody) return finish(false, false, 0, 0, 0, "Need portal TSV");
  if (fetched != ManifestFetch::Ok) {
    return finish(false, false, 0, 0, 0, ttl::ttlSyncErrorText(status, "", ""));
  }

  const int total = countNewsManifestLines(ttl::kNewsManifestPath);
  logLine("manifest " + std::to_string(total) + " " + heapHint());

  if (!Storage.exists(ttl::kNewsDirectory) && !Storage.mkdir(ttl::kNewsDirectory))
    return finish(false, false, 0, 0, 0, "SD error");

  if (total <= 0) {
    writeNewsIndexFromManifest();
    TtlSyncRunResult empty = finish(true, false, 0, 0, 0, "No articles yet");
    empty.removed = pruneNewsFromManifest();
    pruneNewsExpiredAgainstManifest();
    return empty;
  }

  logLine("download start " + heapHint());

  int saved = 0;
  int skipped = 0;
  int failed = 0;
  bool lowMemory = false;
  bool cancelled = false;
  bool unpaired = false;
  int index = 0;

  // Articles the retention sweep deleted: while the portal still lists them they stay off the device.
  std::vector<std::string> expiredNews;
  ttl::ttlLoadNewsExpired(expiredNews);

  HalFile manifest;
  if (!Storage.openFileForRead("TTL", ttl::kNewsManifestPath, manifest))
    return finish(false, false, 0, 0, 0, "SD error");

  char line[kNewsLineCap];
  char id[40], source[80], section[48], title[kNewsLineCap], lang[16], logo[80];
  uint64_t fileSize = 0;
  bool hasFileSize = false;
  while (readLine(manifest, line, sizeof(line))) {
    pump(callbacks);
    if (stopRequested(callbacks)) {
      cancelled = true;
      break;
    }
    if (!parseNewsTsvLine(line, id, sizeof(id), source, sizeof(source), section, sizeof(section), fileSize, hasFileSize,
                          title, sizeof(title), lang, sizeof(lang), logo, sizeof(logo))) {
      continue;
    }
    ++index;
    const std::string fileName = std::string("news-") + id + ".epub";
    const std::string dest = std::string(ttl::kNewsDirectory) + "/" + fileName;
    const std::string label = title[0] ? title : fileName;
    bool exists = false;
    uint64_t size = 0;
    if (!existingSize(dest, exists, size)) {
      ++failed;
      logLine("error " + label);
      continue;
    }
    if (!exists && ttl::ttlNewsIsRead(expiredNews, fileName)) {
      ++skipped;
      logLine("expired " + label);
      continue;
    }
    if (ttl::ttlPlanDownload(exists, size, hasFileSize, fileSize) == ttl::TtlBookAction::Skip) {
      ++skipped;
      logLine("skip " + label);
      continue;
    }

    // Free the screen's caches and check again before stopping; a stop schedules a capped resume.
    if (!waitForNewsHeap(callbacks)) {
      lowMemory = true;
      logLine("Low memory " + heapHint());
      break;
    }

    std::string logoId;
    std::string logoCode;
    ttl::ttlParseNewsLogoToken(logo, logoId, logoCode);
    notify(callbacks, TtlSyncPhase::Download, index, total, label, source, lang, logoId.c_str());
    if (callbacks.onProgress != nullptr) {
      callbacks.onProgress(0, hasFileSize ? static_cast<size_t>(fileSize) : 0, callbacks.ctx);
    }

    const std::string url = ttl::ttlNewsArticleUrl(TTL_STORE.serverUrl(), id);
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
      cancelled = true;
      break;
    }
    if (downloaded == HttpDownloader::UNAUTHORIZED) {
      TTL_STORE.setToken("");
      if (!TTL_STORE.saveToFile()) LOG_ERR("TTL", "Could not clear device token");
      ++failed;
      logLine("error " + label);
      unpaired = true;
      break;
    }
    if (downloaded != HttpDownloader::OK) {
      ++failed;
      logLine("error " + label);
      continue;
    }

    bool wrote = false;
    uint64_t written = 0;
    if (!existingSize(dest, wrote, written) || !wrote || (hasFileSize && written != fileSize)) {
      Storage.remove(dest.c_str());
      ++failed;
      logLine("error " + label);
      continue;
    }
    ++saved;
    logLine("saved " + label);
  }
  manifest.close();

  writeNewsIndexFromManifest();
  const bool completeRun = !lowMemory && !cancelled && !unpaired;
  int removed = completeRun ? pruneNewsFromManifest() : 0;
  if (completeRun) pruneNewsExpiredAgainstManifest();
  // Stamp what just arrived and drop what has outlived "Keep news on device".
  removed += ttl::ttlSweepNewsRetention(SETTINGS.ttlNewsKeepDays, true);
  if (completeRun) downloadNewsLogos(callbacks, token);
  if (lowMemory) {
    ttl::ttlRequestNewsRetry();
  } else if (!cancelled && !unpaired) {
    Storage.remove(ttl::kNewsRetryPath);
  }

  if (cancelled) {
    TtlSyncRunResult result = finish(false, true, saved, skipped, failed, "Cancelled");
    result.removed = removed;
    collectNewsItems(result.items);
    return result;
  }
  if (unpaired) {
    TtlSyncRunResult result = finish(false, false, saved, skipped, failed, "Pair with code");
    result.removed = removed;
    collectNewsItems(result.items);
    return result;
  }

  std::string summary;
  if (lowMemory) {
    summary = saved + skipped > 0 ? "Low memory — tap Deliver Now to finish" : "Low memory";
  } else {
    std::vector<TtlSyncItem> items;
    collectNewsItems(items);
    summary = std::to_string(items.size()) + " articles, " + std::to_string(saved) + " new";
    TtlSyncRunResult result = finish(failed == 0, false, saved, skipped, failed, summary);
    result.removed = removed;
    result.items = std::move(items);
    return result;
  }
  TtlSyncRunResult result = finish(false, false, saved, skipped, failed, summary);
  result.removed = removed;
  collectNewsItems(result.items);
  return result;
}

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
  logLine("start");
  if (!heapReady()) return finish(false, false, 0, 0, 0, "Low memory " + heapHint());

  std::string token = TTL_STORE.token();
  if (token.empty()) return finish(false, false, 0, 0, 0, "Pair with code");

  notify(callbacks, TtlSyncPhase::Manifest, 0, 0, "");
  if (!heapReady()) return finish(false, false, 0, 0, 0, "Low memory " + heapHint());

  std::string payload;
  int status = 0;
  const ManifestFetch fetched = fetchManifest(ttl::ttlManifestUrl(TTL_STORE.serverUrl()), token, payload, status);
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
