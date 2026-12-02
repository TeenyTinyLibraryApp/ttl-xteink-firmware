// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSystemFiles.h"

#include <HalStorage.h>
#include <Logging.h>
#include <common/FsApiConstants.h>

#include "ttl/TtlSyncCore.h"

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

bool loadIndexEntries(std::vector<TtlNewsIndexEntry>& entries) {
  entries.clear();
  std::string text;
  if (!Storage.exists(kNewsIndexPath)) return true;
  if (!Storage.readFileToString("TTL", kNewsIndexPath, 48 * 1024, text)) return false;
  return text.empty() || ttlParseNewsIndex(text, entries);
}

}  // namespace

bool ttlLoadNewsRead(std::vector<std::string>& filenames) {
  filenames.clear();
  std::string text;
  if (!readSmallText(kNewsReadPath, text, 4096)) return false;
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

bool ttlSaveNewsResume(const TtlNewsResume& resume) {
  return writeSmallText(kNewsCursorPath, ttlFormatNewsResume(resume));
}

bool ttlLoadNewsResume(TtlNewsResume& resume) {
  resume = {};
  std::string text;
  if (!readSmallText(kNewsCursorPath, text, 1024)) return false;
  return !text.empty() && ttlParseNewsResume(text, resume);
}

TtlNewsResume ttlFinishNewsArticle(const std::string& bookPath) {
  const std::string filename = ttlNewsFilenameFromPath(bookPath);
  std::vector<TtlNewsIndexEntry> entries;
  loadIndexEntries(entries);

  std::vector<std::string> read;
  ttlLoadNewsRead(read);
  read = ttlMarkNewsRead(std::move(read), filename);
  read = ttlPruneNewsRead(read, entries);
  ttlSaveNewsRead(read);

  TtlNewsResume resume;
  if (!ttlLoadNewsResume(resume) || resume.articleFilename != filename) {
    resume = {};
    for (const auto& entry : entries) {
      if (entry.filename == filename) {
        resume.source = entry.source;
        resume.section = entry.section;
        resume.articleFilename = filename;
        break;
      }
    }
  }
  if (resume.articleFilename.empty()) resume.articleFilename = filename;

  std::vector<TtlNewsIndexEntry> articles;
  const bool allSection = resume.section.empty() || resume.section == kNewsAllSection;
  for (const auto& entry : entries) {
    if (!resume.source.empty() && entry.source != resume.source) continue;
    if (!allSection && entry.section != resume.section) continue;
    articles.push_back(entry);
  }
  int current = -1;
  for (int i = 0; i < static_cast<int>(articles.size()); ++i) {
    if (articles[static_cast<size_t>(i)].filename == filename) {
      current = i;
      break;
    }
  }
  const int next = ttlNextNewsArticleIndex(articles, current, read);
  if (next >= 0 && next < static_cast<int>(articles.size())) {
    resume.articleFilename = articles[static_cast<size_t>(next)].filename;
  }
  ttlSaveNewsResume(resume);
  return resume;
}

bool ttlRequestNewsRetry() {
  std::string text;
  if (!readSmallText(kNewsRetryPath, text, 16)) return false;
  if (text.find("used") != std::string::npos) return true;  // already retried once
  return writeSmallText(kNewsRetryPath, "pending");
}

bool ttlConsumeNewsRetry() {
  std::string text;
  if (!readSmallText(kNewsRetryPath, text, 16)) return false;
  if (text.find("pending") == std::string::npos) return false;
  writeSmallText(kNewsRetryPath, "used");
  return true;
}

}  // namespace ttl
