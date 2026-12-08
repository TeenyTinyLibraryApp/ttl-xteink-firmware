// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSystemFiles.h"

#include <HalStorage.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <common/FsApiConstants.h>

#include <algorithm>
#include <iterator>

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

namespace {
void migrateNewsToApp();
}  // namespace

void ttlMigrateLegacySystemFiles() {
  if (!ttlEnsureSystemFolders()) return;
  migrateNewsToApp();

  if (Storage.exists(kLegacyNewsIndexPath)) {
    if (!moveOrCopy(kLegacyNewsIndexPath, kNewsIndexPath)) {
      LOG_ERR("TTL", "Could not move news index");
    }
  }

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

bool loadIndexEntries(std::vector<TtlNewsIndexEntry>& entries) { return ttlLoadNewsIndex(entries); }

}  // namespace

bool ttlHeapHasRoom(const size_t bytes) {
#if defined(ARDUINO)
  return heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= bytes;
#else
  (void)bytes;
  return true;
#endif
}

bool ttlLoadNewsIndex(std::vector<TtlNewsIndexEntry>& entries) { return ttlLoadNewsIndexFile(kNewsIndexPath, entries); }

bool ttlLoadNewsIndexFile(const char* path, std::vector<TtlNewsIndexEntry>& entries) {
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
    TtlNewsIndexEntry entry;
    if (!ttlParseNewsIndexLine(line, entry)) return true;  // skip one bad line, keep the rest
    if (entries.size() == entries.capacity()) {
      if (!ttlHeapHasRoom(kMinFreeBlock + (entries.capacity() + 16) * sizeof(TtlNewsIndexEntry))) return false;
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
    LOG_ERR("TTL", "news index: low memory, %u entries dropped", static_cast<unsigned>(entries.size()));
    std::vector<TtlNewsIndexEntry>().swap(entries);
  }
  return ok;
}

bool ttlLoadNewsRead(std::vector<std::string>& filenames) { return ttlLoadNewsReadFile(kNewsReadPath, filenames); }

bool ttlLoadNewsReadFile(const char* path, std::vector<std::string>& filenames) {
  filenames.clear();
  std::string text;
  if (!readSmallText(path, text, 4096)) return false;
  return ttlParseNewsRead(text, filenames);
}

bool ttlSaveNewsRead(const std::vector<std::string>& filenames) {
  return writeSmallText(kNewsReadPath, ttlFormatNewsRead(filenames));
}

void ttlPruneStoredNewsRead(const std::vector<TtlNewsIndexEntry>& entries) {
  std::vector<std::string> read;
  if (!ttlLoadNewsRead(read)) return;
  const auto pruned = ttlPruneNewsRead(read, entries);
  if (pruned != read) ttlSaveNewsRead(pruned);
}

namespace {

// N4 (0.9.0): the built-in Newspaper's files move into the News app's folders, once. Articles are renamed
// (same card: no copy, no extra space), read marks are merged, and nothing is deleted before its new copy
// exists, so a cut only repeats the remaining steps on the next boot. The marker is written last.
void migrateNewsToApp() {
  if (Storage.exists(kNewsMigratedPath)) return;
  if (!ensureDir(kNewsDirectory) || !ensureDir(kNewsOutDirectory)) return;
  bool ok = true;

  std::vector<std::string> names;  // listed first: renaming while iterating a FAT folder can skip entries
  auto dir = Storage.open(kLegacyNewsDirectory);
  if (dir && dir.isDirectory()) {
    char name[128];
    for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
      file.getName(name, sizeof(name));
      if (!file.isDirectory() && ttlIsNewsFilename(name)) names.emplace_back(name);
    }
  }
  if (dir) dir.close();
  for (const auto& name : names) {
    const std::string from = std::string(kLegacyNewsDirectory) + "/" + name;
    const std::string to = std::string(kNewsDirectory) + "/" + name;
    // The N2 mirror may already have put a copy in In/: keep that one.
    if (Storage.exists(to.c_str()) ? Storage.remove(from.c_str()) : Storage.rename(from.c_str(), to.c_str())) continue;
    LOG_ERR("TTL", "News move failed: %s", name.c_str());
    ok = false;
  }

  // The system index is the newest (the mirror only copied it).
  if (Storage.exists(kLegacySystemNewsIndexPath) && !Storage.replaceFile(kLegacySystemNewsIndexPath, kNewsIndexPath)) {
    LOG_ERR("TTL", "News index move failed");
    ok = false;
  }

  if (Storage.exists(kLegacyNewsReadPath)) {
    std::vector<std::string> legacy;
    std::vector<std::string> read;
    ttlLoadNewsReadFile(kLegacyNewsReadPath, legacy);
    ttlLoadNewsRead(read);
    for (const auto& name : legacy) read = ttlMarkNewsRead(std::move(read), name);
    if (ttlSaveNewsRead(read)) {
      Storage.remove(kLegacyNewsReadPath);
    } else {
      ok = false;
    }
  }

  if (Storage.exists(kLegacyNewsCursorPath)) Storage.remove(kLegacyNewsCursorPath);  // the app keeps its own cursor
  if (Storage.exists(kLegacyNewsDirectory)) Storage.rmdir(kLegacyNewsDirectory);     // only when empty
  if (ok && writeSmallText(kNewsMigratedPath, "1\n")) {
    LOG_INF("TTL", "News moved to the News app: %u articles", static_cast<unsigned>(names.size()));
    ttlAppendSyncLog("news moved to the News app: " + std::to_string(names.size()) + " articles");
  }
}

}  // namespace

bool ttlLoadNewsExpired(std::vector<std::string>& filenames) {
  filenames.clear();
  std::string text;
  if (!readSmallText(kNewsExpiredPath, text, 8192)) return false;
  return ttlParseNewsRead(text, filenames);
}

bool ttlSaveNewsExpired(const std::vector<std::string>& filenames) {
  if (filenames.empty()) {
    if (Storage.exists(kNewsExpiredPath)) Storage.remove(kNewsExpiredPath);
    return true;
  }
  return writeSmallText(kNewsExpiredPath, ttlFormatNewsRead(filenames));
}

int ttlSweepNewsRetention(const int keepDays, const bool allowNetworkTime) {
  std::vector<TtlNewsIndexEntry> entries;
  if (!loadIndexEntries(entries) || entries.empty()) return 0;  // an unreadable index is never a reason to delete

  std::vector<std::string> present;
  for (const auto& entry : entries) {
    const std::string path = std::string(kNewsDirectory) + "/" + entry.filename;
    if (Storage.exists(path.c_str())) present.push_back(entry.filename);
  }
  if (present.empty()) return 0;

  std::string stampText;
  if (!readSmallText(kNewsSeenPath, stampText, 16 * 1024)) return 0;
  std::vector<TtlNewsStamp> stamps;
  ttlParseNewsStamps(stampText, stamps);

  // Fail closed: with no trustworthy wall clock (1970 RTC, cold boot, no SNTP yet) nothing is deleted.
  int64_t now = trustedtime::trustedNow();
  if (now == 0 && allowNetworkTime && trustedtime::syncNow(4000)) now = trustedtime::trustedNow();

  const TtlNewsRetentionPlan plan = ttlPlanNewsRetention(present, stamps, now, keepDays);
  if (plan.stampsChanged && !writeSmallText(kNewsSeenPath, ttlFormatNewsStamps(plan.stamps))) {
    LOG_ERR("TTL", "Could not save news-seen");
  }
  if (!plan.clockValid || plan.expire.empty()) return 0;

  std::vector<std::string> removed;
  for (const auto& name : plan.expire) {
    const std::string path = std::string(kNewsDirectory) + "/" + name;
    if (Storage.remove(path.c_str())) {
      removed.push_back(name);
    } else {
      LOG_ERR("TTL", "Could not delete expired news %s", name.c_str());
    }
  }
  if (removed.empty()) return 0;

  std::vector<TtlNewsIndexEntry> remaining;
  std::copy_if(entries.begin(), entries.end(), std::back_inserter(remaining),
               [&removed](const TtlNewsIndexEntry& entry) {
                 return std::find(removed.begin(), removed.end(), entry.filename) == removed.end();
               });
  std::string indexText;
  for (const auto& entry : remaining) indexText += ttlFormatNewsIndexLine(entry);
  if (writeSmallText(kNewsIndexPath, indexText)) ttlPruneStoredNewsRead(remaining);

  // The portal may still list these; remember them so the next sync does not fetch them again.
  std::vector<std::string> expired;
  ttlLoadNewsExpired(expired);
  std::vector<std::string> newlyExpired;
  std::copy_if(removed.begin(), removed.end(), std::back_inserter(newlyExpired), [&expired](const std::string& name) {
    return std::find(expired.begin(), expired.end(), name) == expired.end();
  });
  expired.insert(expired.end(), newlyExpired.begin(), newlyExpired.end());
  ttlSaveNewsExpired(expired);
  return static_cast<int>(removed.size());
}

bool ttlRequestNewsRetry() {
  std::string text;
  if (!readSmallText(kNewsRetryPath, text, 16)) return false;
  const std::string next = ttlNewsRetryRequestText(text, kNewsMaxAutoRetries);
  if (next.empty()) return true;  // resumes used up: wait for Deliver Now
  return writeSmallText(kNewsRetryPath, next);
}

bool ttlConsumeNewsRetry() {
  std::string text;
  if (!readSmallText(kNewsRetryPath, text, 16)) return false;
  std::string next;
  if (!ttlNewsRetryConsume(text, next)) return false;
  writeSmallText(kNewsRetryPath, next);
  return true;
}

void ttlResetNewsRetry() {
  if (Storage.exists(kNewsRetryPath)) Storage.remove(kNewsRetryPath);
}

bool ttlEnsureNewsLogoFolder() {
  return ttlEnsureSystemFolders() && ensureDir(kNewsSystemDirectory) && ensureDir(kNewsLogoDirectory);
}

std::vector<TtlNewsLogoCode> ttlLoadNewsLogoCodes() {
  std::string text;
  if (!readSmallText(kNewsLogoCodesPath, text, 4096)) return {};
  return ttlParseNewsLogoCodes(text);
}

bool ttlSaveNewsLogoCodes(const std::vector<TtlNewsLogoCode>& codes) {
  if (!ttlEnsureNewsLogoFolder()) return false;
  return writeSmallText(kNewsLogoCodesPath, ttlFormatNewsLogoCodes(codes));
}

}  // namespace ttl
