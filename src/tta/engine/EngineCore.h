// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Teeny Tiny Apps engine, pure part (host-tested): daily reading counters, local days, the
// CrossPoint reading-session log line format and the stats.tsv text. No SD, no clock: Engine.cpp
// owns the files and the time.
namespace tta::engine {

// Counter kinds; also the ABI 3 stat_get(kind, dayOffset) numbers. Append only.
enum Stat : uint8_t { kPages, kArticles, kOpened, kFinished, kMinutes, kSyncs, kStatCount };

inline constexpr uint8_t kDays = 64;            // ring of daily records (days.bin)
inline constexpr uint32_t kTurnDwellMs = 2000;  // same rule as ReaderSession: faster flips are skims
inline constexpr uint8_t kFlushTurns = 10;      // SD write every N counted pages

// One day: local days since 1970 (0 = unknown) and the six counters, saturating at 65535.
struct DayRecord {
  uint16_t day = 0;
  uint16_t count[kStatCount] = {};
};
static_assert(sizeof(DayRecord) == 14, "days.bin layout");

// Local days since 1970 for a UTC epoch and an offset in minutes; -1 when the clock is unknown.
constexpr int32_t localDay(const int64_t epoch, const int32_t offsetMinutes) {
  return epoch <= 0 ? -1 : static_cast<int32_t>((epoch + static_cast<int64_t>(offsetMinutes) * 60) / 86400);
}

// Adds n to the record for `day`, starting a new record when `day` is newer than the stored one.
// False (nothing changed) when `day` is older than the record (that slot moved on).
bool addTo(DayRecord& record, uint16_t day, Stat stat, uint32_t n);

// Year*10000 + month*100 + day for local days since 1970.
int32_t ymd(int32_t days);

// ABI 3 time_now(which): 0 local days, 1 minute of day, 2 weekday (0 = Monday), 3 yyyymmdd,
// 4 UTC epoch seconds. -1 for an unknown clock (epoch <= 0) or an unknown field.
int32_t timeField(int64_t epoch, int32_t offsetMinutes, int32_t which);

// One line of /.crosspoint/reading_sessions.jsonl (sync/ReadingSessionLog.h).
struct Session {
  uint32_t docHash = 0;  // FNV-1a of "doc"
  int64_t start = 0;
  uint32_t seconds = 0;
  int32_t tzMinutes = 0;
  uint16_t from = 0;  // basis points of the whole book
  uint16_t to = 0;
};
bool parseSession(std::string_view line, Session& out);
// A session reaching the end screen from before it: one finished book.
constexpr bool finishedBook(const Session& s) { return s.to >= 10000 && s.from < 10000; }

// FNV-1a 32-bit (never 0); also the Out upload change hash.
uint32_t fnv1a(const void* data, size_t size, uint32_t hash = 2166136261u);

// Home's reading numbers from the day ring (records at day % count): today's minutes, the day streak (days in a
// row with reading up to today, or up to yesterday while today has none yet), pages and articles over the last
// 7 days (today included). All 0 when today is 0 (clock unknown).
struct HomeNumbers {
  uint16_t minutesToday = 0;
  uint16_t streakDays = 0;
  uint32_t pagesWeek = 0;
  uint32_t articlesWeek = 0;
};
HomeNumbers homeNumbers(const DayRecord* records, size_t count, uint16_t today);

// stats.tsv for the portal: "yyyy-mm-dd\tpages\tarticles\topened\tfinished\tminutes\tsyncs\n", oldest
// first, days without any count left out. `records` may be in any order; day 0 is skipped.
std::string statsTsv(const DayRecord* records, size_t count);

}  // namespace tta::engine
