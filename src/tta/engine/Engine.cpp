// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/engine/Engine.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Memory.h>
#include <TrustedTime.h>
#include <esp_attr.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <vector>

#include "apps/AppPrefs.h"
#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"
#include "tta/TtaRegistry.h"

namespace tta::engine {

int32_t today() { return localDay(trustedtime::trustedNow(), utcOffsetMinutes()); }

namespace {

constexpr char kDir[] = "/TTL/System/Engine";
constexpr char kDaysPath[] = "/TTL/System/Engine/days.bin";
constexpr char kCursorPath[] = "/TTL/System/Engine/cursor.bin";
constexpr char kSessionLog[] = "/.crosspoint/reading_sessions.jsonl";
constexpr size_t kMaxLine = 512;
constexpr uint32_t kShadowMagic = 0x54544731;  // "TTG1"

// Where the session log was read up to. lastStart guards a replaced (shorter) log.
struct Cursor {
  uint32_t offset = 0;
  uint32_t lastDoc = 0;
  int64_t lastStart = 0;
};

// Today's record in RTC memory: survives deep sleep and restarts, so sleep never loses pages.
struct Shadow {
  uint32_t magic;
  DayRecord record;
};
RTC_NOINIT_ATTR Shadow shadow;

DayRecord current;
bool loaded = false;
uint32_t lastTurnMs = 0;
uint8_t unsaved = 0;

bool readAt(const char* path, const size_t offset, void* data, const size_t size) {
  HalFile file;
  if (!Storage.openFileForRead("TTG", path, file)) return false;
  return file.seekSet(offset) && file.read(static_cast<uint8_t*>(data), size) == static_cast<int>(size);
}

bool writeAt(const char* path, const size_t offset, const void* data, const size_t size) {
  Storage.mkdir(kDir);
  HalFile file = Storage.open(path, O_RDWR | O_CREAT);
  return file && file.seekSet(offset) && file.write(static_cast<const uint8_t*>(data), size) == size;
}

size_t slotOffset(const uint16_t day) { return static_cast<size_t>(day % kDays) * sizeof(DayRecord); }

DayRecord readDay(const uint16_t day) {
  DayRecord record;
  if (!readAt(kDaysPath, slotOffset(day), &record, sizeof(record)) || record.day != day) return DayRecord{day, {}};
  return record;
}

void save() {
  if (current.day != 0 && writeAt(kDaysPath, slotOffset(current.day), &current, sizeof(current))) unsaved = 0;
}

void ensureLoaded() {
  if (loaded) return;
  loaded = true;
  const int32_t day = today();
  if (day > 0) current = readDay(static_cast<uint16_t>(day));
  if (shadow.magic == kShadowMagic && (day <= 0 || shadow.record.day == current.day)) {
    if (day <= 0) current.day = shadow.record.day;
    for (uint8_t i = 0; i < kStatCount; ++i) current.count[i] = std::max(current.count[i], shadow.record.count[i]);
  }
}

// n more of `stat` on `day` (-1 = today, or the current record when the clock is unknown).
void addOn(const int32_t day, const Stat stat, const uint32_t n) {
  ensureLoaded();
  const int32_t target = day > 0 ? day : today();
  if (target <= 0 || target == current.day || target > current.day) {
    if (target > current.day && current.day != 0) save();
    addTo(current, target > 0 ? static_cast<uint16_t>(target) : current.day, stat, n);
    shadow = Shadow{kShadowMagic, current};
    ++unsaved;
    return;
  }
  if (current.day - target >= kDays) return;  // older than the ring
  DayRecord record = readDay(static_cast<uint16_t>(target));
  if (addTo(record, static_cast<uint16_t>(target), stat, n))
    writeAt(kDaysPath, slotOffset(record.day), &record, sizeof(record));
}

// Reads the line at offset (no newline) and moves past it; false at the end or on an unfinished line.
bool readLine(HalFile& file, uint32_t& offset, char* line) {
  if (!file.seekSet(offset)) return false;
  const int got = file.read(reinterpret_cast<uint8_t*>(line), kMaxLine);
  if (got <= 0) return false;
  const void* newline = memchr(line, '\n', static_cast<size_t>(got));
  if (!newline) {
    if (got < static_cast<int>(kMaxLine)) return false;
    offset += kMaxLine;  // overlong line: skip a chunk, the parser drops the rest
    line[0] = '\0';
    return true;
  }
  const size_t length = static_cast<const char*>(newline) - line;
  line[length] = '\0';
  offset += static_cast<uint32_t>(length + 1);
  return true;
}

void tailSessions() {
  HalFile file;
  if (!Storage.openFileForRead("TTG", kSessionLog, file)) return;
  Cursor cursor;
  readAt(kCursorPath, 0, &cursor, sizeof(cursor));
  if (cursor.offset > file.size()) cursor.offset = 0;  // log replaced: lastStart skips what was counted
  const auto buffer = makeUniqueNoThrow<char[]>(kMaxLine + 1);
  if (!buffer) return;
  const uint32_t before = cursor.offset;
  Session session;
  while (readLine(file, cursor.offset, buffer.get())) {
    if (!parseSession(buffer.get(), session) || session.start <= cursor.lastStart) continue;
    const int32_t day = localDay(session.start, session.tzMinutes);
    addOn(day, kMinutes, (session.seconds + 30) / 60);
    if (session.docHash != cursor.lastDoc) addOn(day, kOpened, 1);
    if (finishedBook(session)) addOn(day, kFinished, 1);
    cursor.lastDoc = session.docHash;
    cursor.lastStart = session.start;
  }
  file.close();
  if (cursor.offset != before) writeAt(kCursorPath, 0, &cursor, sizeof(cursor));
}

// The whole day ring (896 B), with today's unsaved record on top.
std::vector<DayRecord> loadRecords() {
  std::vector<DayRecord> records(kDays);
  HalFile file;
  if (Storage.openFileForRead("TTG", kDaysPath, file)) {
    file.read(reinterpret_cast<uint8_t*>(records.data()), records.size() * sizeof(DayRecord));
    file.close();
  }
  if (current.day != 0) records[current.day % kDays] = current;
  return records;
}

void writeStats(const std::string& id) {
  const std::vector<DayRecord> records = loadRecords();
  const std::string text = statsTsv(records.data(), records.size());
  const std::string path = appPath(id, "Out", "stats.tsv");
  const bool exists = Storage.exists(path.c_str());
  if (!outWriteFits(static_cast<uint32_t>(text.size()), exists, outFileCount(id))) return;
  Storage.mkdir(appPath(id, "Out").c_str());
  HalFile out = Storage.open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC);
  if (out) out.write(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // namespace

int32_t utcOffsetMinutes() {
  const time_t now = time(nullptr);
  struct tm local;
  struct tm utc;
  localtime_r(&now, &local);
  gmtime_r(&now, &utc);
  utc.tm_isdst = local.tm_isdst;  // UTC fields read as local time shift by exactly the offset
  return std::clamp(static_cast<int>((now - mktime(&utc)) / 60), -720, 840);
}

void onPageTurn(const bool forward, const bool succeeded) {
  if (!forward || !succeeded) return;
  const uint32_t now = millis();
  const bool counted = lastTurnMs == 0 || now - lastTurnMs >= kTurnDwellMs;
  lastTurnMs = now;
  if (!counted) return;
  addOn(-1, kPages, 1);
  if (unsaved >= kFlushTurns) save();
}

void add(const Stat stat, const uint32_t n) { addOn(-1, stat, n); }

void settle() {
  ensureLoaded();
  tailSessions();
  if (unsaved > 0) save();
}

void onSync() {
  add(kSyncs);
  settle();
  for (const AppEntry& app : scanApps()) {
    Manifest manifest;
    if (readManifest(app.id, manifest) && (manifest.permissions & kPermStats) != 0) writeStats(app.id);
  }
}

bool homeNumbers(HomeNumbers& out) {
  settle();
  const int32_t day = today();
  if (day <= 0) return false;
  std::vector<DayRecord> records = loadRecords();
  // Other devices' share (days-others.bin, written by the reading-state sync): Home shows every device together.
  std::vector<DayRecord> others(kDays);
  HalFile othersFile;
  if (Storage.openFileForRead("TTG", "/TTL/System/Engine/days-others.bin", othersFile)) {
    othersFile.read(reinterpret_cast<uint8_t*>(others.data()), others.size() * sizeof(DayRecord));
    othersFile.close();
    for (size_t i = 0; i < records.size(); ++i) {
      DayRecord& mine = records[i];
      const DayRecord& other = others[i];
      if (other.day == 0) continue;
      if (mine.day == 0 || mine.day < other.day) mine = DayRecord{other.day, {}};
      if (mine.day != other.day) continue;
      for (uint8_t k = 0; k < kStatCount; ++k) {
        mine.count[k] = static_cast<uint16_t>(std::min<uint32_t>(65535u, mine.count[k] + other.count[k]));
      }
    }
  }
  out = engine::homeNumbers(records.data(), records.size(), static_cast<uint16_t>(day));
  return true;
}

int32_t stat(const int32_t kind, const int32_t dayOffset) {
  if (kind < 0 || kind >= kStatCount || dayOffset < 0 || dayOffset >= kDays) return -1;
  ensureLoaded();
  const int32_t base = today() > 0 ? today() : current.day;
  const int32_t day = base - dayOffset;
  if (day <= 0) return 0;
  if (day == current.day) return current.count[kind];
  if (day > current.day) return 0;
  return readDay(static_cast<uint16_t>(day)).count[kind];
}

int32_t timeNow(const int32_t which) { return timeField(trustedtime::trustedNow(), utcOffsetMinutes(), which); }

void setBadge(const std::string& appId, const int32_t value, const bool persistent) {
  apps::AppPrefs prefs = apps::loadPrefs();
  if (apps::setBadge(prefs, appId, value, persistent, today())) apps::savePrefs(prefs);
}

}  // namespace tta::engine
