// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlReadingState.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <TrustedTime.h>

#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "activities/reader/ProgressFile.h"
#include "apps/AppRegistry.h"
#include "network/HttpDownloader.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlReadingStateCore.h"
#include "ttl/TtlSyncNet.h"
#include "ttl/TtlSyncStore.h"

namespace {

using tta::engine::DayRecord;
constexpr char kDaysPath[] = "/TTL/System/Engine/days.bin";
constexpr char kOthersPath[] = "/TTL/System/Engine/days-others.bin";
constexpr char kLocalPath[] = "/TTL/System/Engine/reading.bin";
constexpr size_t kRingBytes = tta::engine::kDays * sizeof(DayRecord);
constexpr uint32_t kLocalMagic = 0x31535254;  // "TRS1"
constexpr int kSendDays = 45;
constexpr size_t kMaxReply = 12 * 1024;

// The local Continue Reading snapshot: which book/position, and when it was last seen to change.
struct LocalReading {
  uint32_t magic = kLocalMagic;
  int64_t updatedAt = 0;
  uint16_t chapter = 0;
  uint16_t page = 0;
  char path[256] = {};
};

bool readWhole(const char* path, void* data, const size_t size) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", path, file)) return false;
  const bool ok = file.read(static_cast<uint8_t*>(data), size) == static_cast<int>(size);
  file.close();
  return ok;
}

bool writeWhole(const char* path, const void* data, const size_t size) {
  Storage.mkdir("/TTL/System/Engine");
  HalFile file = Storage.open(path, O_RDWR | O_CREAT | O_TRUNC);
  if (!file) return false;
  const bool ok = file.write(static_cast<const uint8_t*>(data), size) == size;
  file.close();
  return ok;
}

std::vector<DayRecord> readRing(const char* path) {
  std::vector<DayRecord> ring(tta::engine::kDays);
  readWhole(path, ring.data(), kRingBytes);
  return ring;
}

// FAT modification time (local time) as epoch seconds; 0 when unknown.
int64_t modifiedEpoch(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", path.c_str(), file)) return 0;
  const uint32_t packed = file.modificationTime();
  file.close();
  if (packed == 0) return 0;
  const uint16_t date = static_cast<uint16_t>(packed >> 16);
  const uint16_t clock = static_cast<uint16_t>(packed & 0xFFFF);
  struct tm t = {};
  t.tm_year = (date >> 9) + 80;
  t.tm_mon = ((date >> 5) & 0x0F) - 1;
  t.tm_mday = date & 0x1F;
  t.tm_hour = clock >> 11;
  t.tm_min = (clock >> 5) & 0x3F;
  t.tm_sec = (clock & 0x1F) * 2;
  t.tm_isdst = -1;
  const time_t epoch = mktime(&t);  // tm is local time, as mktime expects
  return epoch > 0 ? static_cast<int64_t>(epoch) : 0;
}

struct LocalContinue {
  bool have = false;
  std::string path;
  std::string title;
  std::string author;
  uint16_t chapter = 0;
  uint16_t page = 0;
  int64_t updatedAt = 0;
};

std::string progressPath(const std::string& book) {
  auto epub = makeUniqueNoThrow<Epub>(book, "/.crosspoint");
  return epub ? epub->getCachePath() + "/progress.bin" : std::string();
}

// Home's Continue Reading book: the newest recent book still on the card (app documents are not books).
LocalContinue localContinue() {
  LocalContinue out;
  RECENT_BOOKS.loadFromFile();
  for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
    if (apps::isAppDocument(book.path) || !FsHelpers::hasReflowableBookExtension(book.path)) continue;
    if (!Storage.exists(book.path.c_str())) continue;
    out.have = true;
    out.path = book.path;
    out.title = book.title;
    out.author = book.author;
    break;
  }
  if (!out.have) return out;
  const std::string progress = progressPath(out.path);
  uint8_t data[10] = {};
  HalFile file;
  int size = 0;
  if (!progress.empty() && Storage.openFileForRead("TTL", progress.c_str(), file)) {
    size = file.read(data, sizeof(data));
    file.close();
  }
  if (size == 4 || size == 6 || size == 10) {
    out.chapter = static_cast<uint16_t>(data[0] | (data[1] << 8));
    out.page = static_cast<uint16_t>(data[2] | (data[3] << 8));
    if (out.page == UINT16_MAX) out.page = 0;
  }

  LocalReading saved;
  const bool haveSaved = readWhole(kLocalPath, &saved, sizeof(saved)) && saved.magic == kLocalMagic;
  saved.path[sizeof(saved.path) - 1] = '\0';
  const bool same = haveSaved && out.path == saved.path && out.chapter == saved.chapter && out.page == saved.page;
  if (same) {
    out.updatedAt = saved.updatedAt;
  } else {
    const int64_t modified = progress.empty() ? 0 : modifiedEpoch(progress);
    const int64_t now = trustedtime::trustedNow();
    out.updatedAt = modified > 0 ? modified : now;
    if (haveSaved && out.updatedAt <= saved.updatedAt) out.updatedAt = saved.updatedAt + 1;
    LocalReading next;
    next.updatedAt = out.updatedAt;
    next.chapter = out.chapter;
    next.page = out.page;
    std::strncpy(next.path, out.path.c_str(), sizeof(next.path) - 1);
    writeWhole(kLocalPath, &next, sizeof(next));
  }
  return out;
}

void rememberLocal(const std::string& path, const uint16_t chapter, const uint16_t page, const int64_t updatedAt) {
  LocalReading next;
  next.updatedAt = updatedAt;
  next.chapter = chapter;
  next.page = page;
  std::strncpy(next.path, path.c_str(), sizeof(next.path) - 1);
  writeWhole(kLocalPath, &next, sizeof(next));
}

std::string buildRequest(const std::vector<DayRecord>& local, const int32_t today, const LocalContinue& cont) {
  JsonDocument doc;
  JsonArray days = doc["days"].to<JsonArray>();
  for (int offset = 0; offset < kSendDays && today - offset > 0; ++offset) {
    const uint16_t day = static_cast<uint16_t>(today - offset);
    const DayRecord& r = local[day % tta::engine::kDays];
    if (r.day != day) continue;
    JsonObject d = days.add<JsonObject>();
    d["day"] = ttl::ymdText(day);
    d["reading_seconds"] = static_cast<uint32_t>(r.count[tta::engine::kMinutes]) * 60;
    d["pages_read"] = r.count[tta::engine::kPages];
    d["articles_read"] = r.count[tta::engine::kArticles];
  }
  if (cont.have && cont.updatedAt > 0) {
    JsonObject c = doc["continue"].to<JsonObject>();
    c["file_name"] = cont.path;
    c["title"] = cont.title;
    c["author"] = cont.author;
    c["chapter"] = cont.chapter;
    c["page"] = cont.page;
    c["updated_at"] = cont.updatedAt;
  }
  doc["tz_minutes"] = tta::engine::utcOffsetMinutes();
  std::string body;
  serializeJson(doc, body);
  return body;
}

// Applies the portal's newest Continue Reading when it is newer and the book is on the card.
void applyContinue(const ttl::ContinueState& remote, const LocalContinue& local) {
  if (!ttl::remoteContinueNewer(remote, local.have ? local.updatedAt : 0)) return;
  const std::string& path = remote.fileName;
  if (path[0] != '/' || path.find("..") != std::string::npos || !FsHelpers::hasReflowableBookExtension(path) ||
      apps::isAppDocument(path) || !Storage.exists(path.c_str())) {
    ttlsync::logLine("reading state: newer book not on card");
    return;
  }
  auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub) return;
  const std::string cache = epub->getCachePath();
  epub.reset();
  if (!Storage.exists(cache.c_str())) Storage.mkdir(cache.c_str());
  const uint8_t data[6] = {static_cast<uint8_t>(remote.chapter & 0xFF),
                           static_cast<uint8_t>(remote.chapter >> 8),
                           static_cast<uint8_t>(remote.page & 0xFF),
                           static_cast<uint8_t>(remote.page >> 8),
                           0,
                           0};
  if (!ProgressFile::writeAtomic(cache, data, sizeof(data))) return;
  std::string cover;
  for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
    if (book.path == path) cover = book.coverBmpPath;  // keep a cover already made for this book
  }
  RECENT_BOOKS.addBook(path, remote.title, remote.author, cover);
  rememberLocal(path, remote.chapter, remote.page, remote.updatedAt);
  ttlsync::logLine("reading state: continue from other device");
}

}  // namespace

void ttlSyncReadingState(const TtlSyncCallbacks& callbacks) {
  const std::string token = TTL_STORE.token();
  if (token.empty() || ttlsync::stopRequested(callbacks)) return;
  const int32_t today = tta::engine::today();
  if (today <= 0) return;  // clock unknown: days cannot be named
  tta::engine::settle();

  const std::vector<DayRecord> local = readRing(kDaysPath);
  const LocalContinue cont = localContinue();
  const std::string body = buildRequest(local, today, cont);

  std::string base = TTL_STORE.serverUrl();
  while (!base.empty() && base.back() == '/') base.pop_back();
  std::vector<HttpDownloader::Header> headers;
  headers.emplace_back("Authorization", "Bearer " + token);
  std::string reply;
  int status = 0;
  ttlsync::pump(callbacks);
  if (!HttpDownloader::postBody(base + "/api/device/reading-state", body, "application/json", headers, reply,
                                &status)) {
    ttlsync::logLine("reading state: HTTP " + std::to_string(status));
    return;
  }
  if (reply.size() > kMaxReply) return;

  JsonDocument doc;
  if (deserializeJson(doc, reply) != DeserializationError::Ok || !doc["ok"].as<bool>()) {
    ttlsync::logLine("reading state: bad reply");
    return;
  }

  std::vector<ttl::RemoteDay> merged;
  for (JsonObjectConst d : doc["days"].as<JsonArrayConst>()) {
    ttl::RemoteDay day;
    day.day = d["day"].as<const char*>() ? d["day"].as<const char*>() : "";
    day.readingSeconds = d["reading_seconds"].as<uint32_t>();
    day.pages = d["pages_read"].as<uint32_t>();
    day.articles = d["articles_read"].as<uint32_t>();
    merged.push_back(std::move(day));
  }
  std::vector<DayRecord> others;
  ttl::othersShare(merged, local.data(), local.size(), static_cast<uint16_t>(today), others);
  std::vector<DayRecord> ring(tta::engine::kDays);
  for (const DayRecord& r : others) ring[r.day % tta::engine::kDays] = r;
  writeWhole(kOthersPath, ring.data(), kRingBytes);

  if (doc["continue"].is<JsonObjectConst>()) {
    JsonObjectConst c = doc["continue"].as<JsonObjectConst>();
    ttl::ContinueState remote;
    remote.fileName = c["file_name"].as<const char*>() ? c["file_name"].as<const char*>() : "";
    remote.title = c["title"].as<const char*>() ? c["title"].as<const char*>() : "";
    remote.author = c["author"].as<const char*>() ? c["author"].as<const char*>() : "";
    remote.chapter = c["chapter"].as<uint16_t>();
    remote.page = c["page"].as<uint16_t>();
    remote.progressPct = c["progress_pct"].as<uint8_t>();
    remote.updatedAt = c["updated_at"].as<int64_t>();
    applyContinue(remote, cont);
  }
  ttlsync::logLine("reading state: synced");
}
