// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/engine/EngineCore.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <array>
#include <cstdio>

namespace tta::engine {

bool addTo(DayRecord& record, const uint16_t day, const Stat stat, const uint32_t n) {
  if (stat >= kStatCount) return false;
  if (day > record.day) record = DayRecord{day, {}};
  if (day < record.day) return false;
  record.count[stat] = static_cast<uint16_t>(std::min<uint32_t>(record.count[stat] + n, 0xFFFFu));
  return true;
}

int32_t ymd(const int32_t days) {
  // Civil date from days since 1970-01-01 (H. Hinnant's algorithm).
  const int32_t z = days + 719468;
  const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int32_t doe = z - era * 146097;
  const int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int32_t mp = (5 * doy + 2) / 153;
  const int32_t d = doy - (153 * mp + 2) / 5 + 1;
  const int32_t m = mp < 10 ? mp + 3 : mp - 9;
  const int32_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
  return y * 10000 + m * 100 + d;
}

int32_t timeField(const int64_t epoch, const int32_t offsetMinutes, const int32_t which) {
  if (epoch <= 0) return -1;
  const int64_t local = epoch + static_cast<int64_t>(offsetMinutes) * 60;
  const int32_t days = static_cast<int32_t>(local / 86400);
  switch (which) {
    case 0:
      return days;
    case 1:
      return static_cast<int32_t>((local % 86400) / 60);
    case 2:
      return (days + 3) % 7;  // 1970-01-01 was a Thursday
    case 3:
      return ymd(days);
    case 4:
      return static_cast<int32_t>(static_cast<uint32_t>(epoch));
    default:
      return -1;
  }
}

uint32_t fnv1a(const void* data, const size_t size, uint32_t hash) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 16777619u;
  return hash == 0 ? 1 : hash;
}

bool parseSession(const std::string_view line, Session& out) {
  JsonDocument doc;
  if (deserializeJson(doc, line.data(), line.size()) != DeserializationError::Ok) return false;
  const char* id = doc["doc"] | "";
  const int64_t start = doc["start"].as<int64_t>();
  if (id[0] == '\0' || start <= 0) return false;
  out.docHash = fnv1a(id, std::char_traits<char>::length(id));
  out.start = start;
  out.seconds = doc["secs"].as<uint32_t>();
  out.tzMinutes = std::clamp(doc["tz"].as<int>(), -720, 840);
  out.from = static_cast<uint16_t>(std::clamp(doc["from"].as<int>(), 0, 10000));
  out.to = static_cast<uint16_t>(std::clamp(doc["to"].as<int>(), 0, 10000));
  return true;
}

HomeNumbers homeNumbers(const DayRecord* records, const size_t count, const uint16_t today) {
  HomeNumbers out;
  if (today == 0 || count == 0) return out;
  const auto at = [records, count](const int32_t day) -> const DayRecord* {
    if (day <= 0) return nullptr;
    const DayRecord& record = records[static_cast<size_t>(day) % count];
    return record.day == day ? &record : nullptr;
  };
  const auto readOn = [&at](const int32_t day) {
    const DayRecord* record = at(day);
    return record && (record->count[kMinutes] > 0 || record->count[kPages] > 0 || record->count[kArticles] > 0);
  };
  if (const DayRecord* record = at(today)) out.minutesToday = record->count[kMinutes];
  for (int32_t back = 0; back < 7; ++back) {
    if (const DayRecord* record = at(today - back)) {
      out.pagesWeek += record->count[kPages];
      out.articlesWeek += record->count[kArticles];
    }
  }
  for (int32_t day = readOn(today) ? today : today - 1; out.streakDays < count && readOn(day); --day) ++out.streakDays;
  return out;
}

std::string statsTsv(const DayRecord* records, const size_t count) {
  std::array<const DayRecord*, kDays> sorted{};
  size_t used = 0;
  for (size_t i = 0; i < count && used < sorted.size(); ++i) {
    const DayRecord& r = records[i];
    if (r.day != 0 && std::any_of(std::begin(r.count), std::end(r.count), [](uint16_t c) { return c != 0; })) {
      sorted[used++] = &r;
    }
  }
  std::sort(sorted.begin(), sorted.begin() + used,
            [](const DayRecord* a, const DayRecord* b) { return a->day < b->day; });
  std::string text;
  text.reserve(used * 36);
  char line[64];
  for (size_t i = 0; i < used; ++i) {
    const DayRecord& r = *sorted[i];
    const int32_t date = ymd(r.day);
    snprintf(line, sizeof(line), "%04d-%02d-%02d\t%u\t%u\t%u\t%u\t%u\t%u\n", static_cast<int>(date / 10000),
             static_cast<int>(date / 100 % 100), static_cast<int>(date % 100), r.count[0], r.count[1], r.count[2],
             r.count[3], r.count[4], r.count[5]);
    text += line;
  }
  return text;
}

}  // namespace tta::engine
