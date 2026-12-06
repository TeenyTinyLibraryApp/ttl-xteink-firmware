// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlSyncLog.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>
#include <common/FsApiConstants.h>

#include <cstdio>
#include <ctime>

#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSystemFiles.h"

namespace {

constexpr uint64_t kMaxBytes = ttl::kMaxSyncLogBytes;
constexpr uint64_t kKeepBytes = ttl::kMaxSyncLogBytes / 2;
constexpr char kTmpPath[] = "/TTL/System/Out/ttl-sync-log.tmp";

std::string nowStamp() {
  const time_t now = time(nullptr);
  if (now > 1700000000) {
    struct tm parts{};
    gmtime_r(&now, &parts);
    char buf[32];
    if (std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &parts) > 0) return buf;
  }
  char buf[32];
  std::snprintf(buf, sizeof(buf), "uptime-%lu", static_cast<unsigned long>(millis()));
  return buf;
}

// Copy the last kKeepBytes (starting at a newline) using a small stack buffer.
bool rotateSyncLog() {
  HalFile input;
  if (!Storage.openFileForRead("TTL", ttl::kSyncLogPath, input)) return false;
  const uint64_t size = input.fileSize64();
  uint64_t start = size > kKeepBytes ? size - kKeepBytes : 0;
  if (start > 0) {
    if (!input.seek64(start)) {
      input.close();
      return false;
    }
    char skip[128];
    const int got = input.read(skip, sizeof(skip));
    if (got < 0) {
      input.close();
      return false;
    }
    int offset = 0;
    while (offset < got && skip[offset] != '\n') ++offset;
    if (offset < got) ++offset;  // start after the newline
    if (offset < got) {
      // Rewind the unused tail of this block so the copy loop can reread it.
      if (!input.seek64(start + static_cast<uint64_t>(offset))) {
        input.close();
        return false;
      }
    }
  }

  HalFile output = Storage.open(kTmpPath, O_WRONLY | O_CREAT | O_TRUNC);
  if (!output) {
    input.close();
    return false;
  }
  char buf[256];
  int got = 0;
  while ((got = input.read(buf, sizeof(buf))) > 0) {
    if (output.write(buf, static_cast<size_t>(got)) != static_cast<size_t>(got)) {
      output.close();
      input.close();
      Storage.remove(kTmpPath);
      return false;
    }
  }
  output.close();
  input.close();
  if (got < 0) {
    Storage.remove(kTmpPath);
    return false;
  }
  return Storage.replaceFile(kTmpPath, ttl::kSyncLogPath);
}

}  // namespace

bool ttlAppendSyncLog(const std::string& line) {
  ttl::ttlEnsureSystemFolders();

  std::string stamped = nowStamp();
  stamped.push_back(' ');
  stamped += line;
  if (stamped.empty() || stamped.back() != '\n') stamped.push_back('\n');

  HalFile file = Storage.open(ttl::kSyncLogPath, O_WRONLY | O_CREAT | O_APPEND);
  if (!file || !file.isOpen()) {
    LOG_ERR("TTL", "Could not write sync log");
    return false;
  }
  const size_t wrote = file.write(stamped.data(), stamped.size());
  const uint64_t size = file.fileSize64();
  file.close();
  if (wrote != stamped.size()) {
    LOG_ERR("TTL", "Could not write sync log");
    return false;
  }
  if (size > kMaxBytes && !rotateSyncLog()) LOG_ERR("TTL", "Could not trim sync log");
  ttl::ttlMarkSystemFileDirty("ttl-sync-log.txt");
  return true;
}
