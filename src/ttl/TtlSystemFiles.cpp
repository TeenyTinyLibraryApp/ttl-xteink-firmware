// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSystemFiles.h"

#include <HalStorage.h>
#include <Logging.h>
#include <common/FsApiConstants.h>

#include <algorithm>

#include "tta/TtaLimits.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSyncLog.h"

#if defined(ARDUINO)
#include <esp_heap_caps.h>
#endif

namespace ttl {
namespace {

bool ensureDir(const char* path) {
  if (Storage.exists(path)) return true;
  if (Storage.mkdir(path)) return true;
  LOG_ERR("TTL", "Could not create %s", path);
  return false;
}

bool copyAll(const char* src, const char* dest) {
  HalFile input;
  if (!Storage.openFileForRead("TTL", src, input)) return false;
  HalFile output = Storage.open(dest, O_WRONLY | O_CREAT | O_TRUNC);
  if (!output) {
    input.close();
    return false;
  }
  char buf[256];
  int got = 0;
  bool ok = true;
  while ((got = input.read(buf, sizeof(buf))) > 0) {
    if (output.write(buf, static_cast<size_t>(got)) != static_cast<size_t>(got)) {
      ok = false;
      break;
    }
  }
  if (got < 0) ok = false;
  output.close();
  input.close();
  if (!ok) Storage.remove(dest);
  return ok;
}

bool copyRange(HalFile& input, HalFile& output, uint64_t start, uint64_t length) {
  if (length == 0) return true;
  if (!input.seek64(start)) return false;
  char buf[256];
  uint64_t left = length;
  while (left > 0) {
    const size_t chunk = left > sizeof(buf) ? sizeof(buf) : static_cast<size_t>(left);
    const int got = input.read(buf, chunk);
    if (got <= 0) return false;
    if (output.write(buf, static_cast<size_t>(got)) != static_cast<size_t>(got)) return false;
    left -= static_cast<uint64_t>(got);
  }
  return true;
}

bool copyCappedCrash(const char* src, const char* dest) {
  HalFile input;
  if (!Storage.openFileForRead("TTL", src, input)) return false;
  const uint64_t size = input.fileSize64();
  HalFile output = Storage.open(dest, O_WRONLY | O_CREAT | O_TRUNC);
  if (!output) {
    input.close();
    return false;
  }

  bool ok = false;
  if (size <= kMaxCrashReportBytes) {
    ok = copyRange(input, output, 0, size);
  } else {
    const uint64_t head = 1024;
    const char mark[] = "...\n";
    const uint64_t tail = static_cast<uint64_t>(kMaxCrashReportBytes) - head - 4;
    ok = copyRange(input, output, 0, head) && output.write(mark, 4) == 4 && copyRange(input, output, size - tail, tail);
  }
  output.close();
  input.close();
  if (!ok) Storage.remove(dest);
  return ok;
}

bool moveOrCopy(const char* src, const char* dest) {
  if (Storage.exists(dest)) {
    if (!Storage.remove(src)) LOG_ERR("TTL", "Could not remove %s", src);
    return true;
  }
  if (Storage.rename(src, dest)) return true;
  if (!copyAll(src, dest)) return false;
  Storage.remove(src);
  return true;
}

bool readOutState(std::string& text) {
  text.clear();
  if (!Storage.exists(kOutStatePath)) return true;
  return Storage.readFileToString("TTL", kOutStatePath, 4096, text);
}

bool writeOutState(const std::string& text) {
  if (!ttlEnsureSystemFolders()) return false;
  HalFile file = Storage.open(kOutStatePath, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  const bool ok = text.empty() || file.write(text.data(), text.size()) == text.size();
  file.close();
  if (!ok) Storage.remove(kOutStatePath);
  return ok;
}

}  // namespace

bool ttlEnsureSystemFolders() {
  return ensureDir(kBookDirectory) && ensureDir(kSystemDirectory) && ensureDir(kSystemInDirectory) &&
         ensureDir(kSystemOutDirectory);
}

void ttlMigrateLegacySystemFiles() {
  if (!ttlEnsureSystemFolders()) return;
  if (Storage.exists(kLegacySyncLogPath)) {
    if (!moveOrCopy(kLegacySyncLogPath, kSyncLogPath)) {
      LOG_ERR("TTL", "Could not move sync log");
    } else if (Storage.exists(kSyncLogPath)) {
      ttlMarkSystemFileDirty("ttl-sync-log.txt");
    }
  }

  if (Storage.exists(kLegacyCrashReportPath)) {
    if (copyCappedCrash(kLegacyCrashReportPath, kCrashReportPath)) {
      Storage.remove(kLegacyCrashReportPath);
      ttlMarkSystemFileDirty("crash_report.txt");
    } else {
      LOG_ERR("TTL", "Could not copy crash report");
    }
  }
}

bool ttlCopyFileAtomic(const char* src, const char* dest) {
  const std::string tmp = std::string(dest) + ".tmp";
  if (!copyAll(src, tmp.c_str())) return false;
  if (Storage.replaceFile(tmp.c_str(), dest)) return true;
  Storage.remove(tmp.c_str());
  return false;
}

bool ttlMarkSystemFileDirty(const char* filename) {
  if (filename == nullptr || filename[0] == '\0') return false;
  if (!ttlEnsureSystemFolders()) return false;
  std::string text;
  if (!readOutState(text)) return false;
  const std::string next = ttlOutStateSetUploaded(text, filename, false);
  if (next == text) return true;
  return writeOutState(next);
}

bool ttlMarkSystemFileUploaded(const char* filename) {
  if (filename == nullptr || filename[0] == '\0') return false;
  if (!ttlEnsureSystemFolders()) return false;
  std::string text;
  if (!readOutState(text)) return false;
  return writeOutState(ttlOutStateSetUploaded(text, filename, true));
}

bool ttlSystemFileIsUploaded(const char* filename) {
  if (filename == nullptr || filename[0] == '\0') return false;
  std::string text;
  if (!readOutState(text)) return false;
  return ttlOutStateIsUploaded(text, filename);
}

std::vector<TtlSystemOutFile> ttlPendingSystemUploads() {
  ttlMigrateLegacySystemFiles();
  static constexpr TtlSystemOutFile kFiles[] = {
      {"ttl-sync-log.txt", kSyncLogPath},
      {"crash_report.txt", kCrashReportPath},
  };
  std::vector<TtlSystemOutFile> pending;
  for (const auto& file : kFiles) {
    if (!Storage.exists(file.path)) continue;
    HalFile input;
    if (!Storage.openFileForRead("TTL", file.path, input)) continue;
    const uint64_t size = input.fileSize64();
    input.close();
    if (size == 0) continue;
    if (ttlSystemFileIsUploaded(file.filename)) continue;
    pending.push_back(file);
  }
  return pending;
}

namespace {

bool readSmallText(const char* path, std::string& text, size_t cap) {
  text.clear();
  if (!Storage.exists(path)) return true;
  return Storage.readFileToString("TTL", path, cap, text);
}

bool writeSmallText(const char* path, const std::string& text) {
  if (!ttlEnsureSystemFolders()) return false;
  HalFile file = Storage.open(path, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  const bool ok = text.empty() || file.write(text.data(), text.size()) == text.size();
  file.close();
  if (!ok) Storage.remove(path);
  return ok;
}

}  // namespace

bool ttlHeapHasRoom(const size_t bytes) {
#if defined(ARDUINO)
  return heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= bytes;
#else
  (void)bytes;
  return true;
#endif
}

bool ttlLoadDocIndexFile(const char* path, std::vector<TtlDocIndexEntry>& entries) {
  // Streamed line by line with bounded buffers: never holds the whole index as one string.
  entries.clear();
  if (!Storage.exists(path)) return true;
  HalFile file;
  if (!Storage.openFileForRead("TTL", path, file)) return false;
  constexpr size_t kLineCap = 1024;
  constexpr size_t kMaxEntries = 400;
  constexpr size_t kMinFreeBlock = 4096;
  char line[kLineCap];
  char chunk[256];
  size_t n = 0;
  bool overlong = false;
  bool ok = true;
  auto flush = [&]() -> bool {
    line[n] = '\0';
    const bool skip = overlong || n == 0 || (n == 1 && line[0] == '\r');
    n = 0;
    overlong = false;
    if (skip) return true;
    if (entries.size() >= kMaxEntries) return true;
    if (!ttlHeapHasRoom(kMinFreeBlock)) return false;
    TtlDocIndexEntry entry;
    if (!ttlParseDocIndexLine(line, entry)) return true;  // skip one bad line, keep the rest
    if (entries.size() == entries.capacity()) {
      if (!ttlHeapHasRoom(kMinFreeBlock + (entries.capacity() + 16) * sizeof(TtlDocIndexEntry))) return false;
      entries.reserve(entries.capacity() + 16);
    }
    entries.push_back(std::move(entry));
    return true;
  };
  while (ok) {
    const int got = file.read(chunk, sizeof(chunk));
    if (got <= 0) break;
    for (int i = 0; i < got && ok; ++i) {
      const char c = chunk[i];
      if (c == '\n') {
        ok = flush();
      } else if (n + 1 < kLineCap) {
        line[n++] = c;
      } else {
        overlong = true;  // a line longer than the buffer is dropped, never truncated into a bogus entry
      }
    }
  }
  if (ok && n > 0) ok = flush();
  file.close();
  if (!ok) {
    LOG_ERR("TTL", "doc index: low memory, %u entries dropped", static_cast<unsigned>(entries.size()));
    std::vector<TtlDocIndexEntry>().swap(entries);
  }
  return ok;
}

bool ttlLoadDocReadFile(const char* path, std::vector<std::string>& filenames) {
  filenames.clear();
  std::string text;
  if (!readSmallText(path, text, 4096)) return false;
  return ttlParseDocRead(text, filenames);
}

bool ttlRequestFetchRetry() {
  std::string text;
  if (!readSmallText(kFetchRetryPath, text, 16)) return false;
  const std::string next = ttlRetryRequestText(text, kFetchMaxAutoRetries);
  if (next.empty()) return true;  // resumes used up: wait for Deliver Now
  return writeSmallText(kFetchRetryPath, next);
}

bool ttlConsumeFetchRetry() {
  std::string text;
  if (!readSmallText(kFetchRetryPath, text, 16)) return false;
  std::string next;
  if (!ttlRetryConsume(text, next)) return false;
  writeSmallText(kFetchRetryPath, next);
  return true;
}

bool ttlSetFetchApp(const std::string& appId) { return writeSmallText(kFetchAppPath, appId + "\n"); }

std::string ttlFetchApp() {
  std::string text;
  if (!readSmallText(kFetchAppPath, text, 64)) return "";
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
  return tta::isSafeAppId(text) ? text : "";
}

namespace {
int8_t pendingFlags = -1;  // bit 0 firmware, bit 1 apps; -1 until read
}  // namespace

bool ttlSaveUpdates(const std::vector<TtlUpdate>& updates) {
  pendingFlags = -1;
  return writeSmallText(kUpdatesPath, ttlFormatUpdates(updates));
}

std::vector<TtlUpdate> ttlPendingUpdates() {
  std::string text;
  readSmallText(kUpdatesPath, text, 4096);
  std::vector<TtlUpdate> updates = ttlParseUpdates(text);
  updates.erase(
      std::remove_if(updates.begin(), updates.end(),
                     [](const TtlUpdate& u) { return u.kind == 'F' && !ttlVersionNewer(u.version, kVersionNumber); }),
      updates.end());
  if (!updates.empty() && readSmallText(kUpdateIgnorePath, text, 2048)) ttlDropIgnored(updates, text);
  pendingFlags = static_cast<int8_t>((ttlFindUpdate(updates, 'F') ? 1 : 0) | (ttlFindUpdate(updates, 'A') ? 2 : 0));
  return updates;
}

const TtlUpdate* ttlFindUpdate(const std::vector<TtlUpdate>& updates, const char kind, const std::string& id) {
  const auto it = std::find_if(updates.begin(), updates.end(),
                               [&](const TtlUpdate& u) { return u.kind == kind && (id.empty() || u.id == id); });
  return it == updates.end() ? nullptr : &*it;
}

bool ttlIgnoreUpdate(const TtlUpdate& update) {
  std::string text;
  readSmallText(kUpdateIgnorePath, text, 2048);
  if (text.size() > 1536) text.erase(0, text.find('\n', text.size() - 1024) + 1);  // keep the newest skips
  pendingFlags = -1;
  return writeSmallText(kUpdateIgnorePath, text + ttlIgnoreLine(update) + "\n");
}

bool ttlHasPendingUpdate(const char kind) {
  if (pendingFlags < 0) ttlPendingUpdates();
  return (pendingFlags & (kind == 'F' ? 1 : 2)) != 0;
}

std::vector<tta::AppPin> ttlLoadPins() {
  std::string text;
  readSmallText(kAppPinsPath, text, 1024);
  return tta::parsePins(text);
}

bool ttlSavePins(const std::vector<tta::AppPin>& pins) {
  if (pins.empty()) {
    if (Storage.exists(kAppPinsPath)) Storage.remove(kAppPinsPath);
    return true;
  }
  return writeSmallText(kAppPinsPath, tta::formatPins(pins));
}

bool ttlPinApp(const std::string& id, const uint32_t build) {
  std::vector<tta::AppPin> pins = ttlLoadPins();
  pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const tta::AppPin& p) { return p.id == id; }), pins.end());
  pins.push_back({id, build});
  return ttlSavePins(pins);
}

void ttlResetFetchRetry() {
  if (Storage.exists(kFetchRetryPath)) Storage.remove(kFetchRetryPath);
}

}  // namespace ttl
