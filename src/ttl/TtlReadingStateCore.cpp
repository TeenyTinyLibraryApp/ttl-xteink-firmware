// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlReadingStateCore.h"

#include <algorithm>
#include <cstdio>

namespace ttl {

namespace {
uint16_t sat(const uint32_t v) { return static_cast<uint16_t>(std::min<uint32_t>(v, 65535)); }
}  // namespace

int32_t dayFromYmd(const std::string& day) {
  if (day.size() != 10 || day[4] != '-' || day[7] != '-') return -1;
  for (size_t i = 0; i < day.size(); ++i) {
    if (i == 4 || i == 7) continue;
    if (day[i] < '0' || day[i] > '9') return -1;
  }
  const int y = std::stoi(day.substr(0, 4));
  const int m = std::stoi(day.substr(5, 2));
  const int d = std::stoi(day.substr(8, 2));
  if (m < 1 || m > 12 || d < 1 || d > 31 || y < 1970) return -1;
  // Days from civil (Howard Hinnant).
  const int yy = y - (m <= 2 ? 1 : 0);
  const int era = yy / 400;
  const int yoe = yy - era * 400;
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int32_t days = era * 146097 + doe - 719468;
  return ymdText(days) == day ? days : -1;
}

std::string ymdText(const int32_t days) {
  const int32_t v = tta::engine::ymd(days);
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", static_cast<int>(v / 10000), static_cast<int>((v / 100) % 100),
                static_cast<int>(v % 100));
  return buf;
}

void othersShare(const std::vector<RemoteDay>& merged, const tta::engine::DayRecord* local, const size_t localCount,
                 const uint16_t today, std::vector<tta::engine::DayRecord>& out) {
  out.clear();
  if (today == 0 || localCount == 0) return;
  for (const RemoteDay& m : merged) {
    const int32_t day = dayFromYmd(m.day);
    if (day <= 0 || day > today || today - day >= static_cast<int32_t>(localCount)) continue;
    const tta::engine::DayRecord& slot = local[static_cast<size_t>(day) % localCount];
    const bool mine = local != nullptr && slot.day == day;
    const uint32_t mySeconds = mine ? static_cast<uint32_t>(slot.count[tta::engine::kMinutes]) * 60 : 0;
    const uint32_t myPages = mine ? slot.count[tta::engine::kPages] : 0;
    const uint32_t myArticles = mine ? slot.count[tta::engine::kArticles] : 0;
    tta::engine::DayRecord r;
    r.day = static_cast<uint16_t>(day);
    const uint32_t otherSeconds = m.readingSeconds > mySeconds ? m.readingSeconds - mySeconds : 0;
    r.count[tta::engine::kMinutes] = sat((otherSeconds + 30) / 60);
    r.count[tta::engine::kPages] = sat(m.pages > myPages ? m.pages - myPages : 0);
    r.count[tta::engine::kArticles] = sat(m.articles > myArticles ? m.articles - myArticles : 0);
    out.push_back(r);
  }
}

void combineDays(const tta::engine::DayRecord* local, const tta::engine::DayRecord* others, const size_t count,
                 std::vector<tta::engine::DayRecord>& out) {
  out.assign(count, tta::engine::DayRecord{});
  if (count == 0) return;
  for (size_t pass = 0; pass < 2; ++pass) {
    const tta::engine::DayRecord* src = pass == 0 ? local : others;
    if (src == nullptr) continue;
    for (size_t i = 0; i < count; ++i) {
      const tta::engine::DayRecord& s = src[i];
      if (s.day == 0) continue;
      tta::engine::DayRecord& slot = out[s.day % count];
      if (slot.day != 0 && slot.day > s.day) continue;  // an older lap of the ring
      if (slot.day != s.day) slot = tta::engine::DayRecord{s.day, {}};
      for (uint8_t k = 0; k < tta::engine::kStatCount; ++k) {
        slot.count[k] = sat(static_cast<uint32_t>(slot.count[k]) + s.count[k]);
      }
    }
  }
}

bool remoteContinueNewer(const ContinueState& remote, const int64_t localUpdatedAt) {
  return !remote.fileName.empty() && remote.updatedAt > 0 && remote.updatedAt > localUpdatedAt;
}

bool SkipItemState::takeSkip(const bool cancel) {
  const bool skip = requested && !cancel;
  requested = false;
  if (skip) ++skipped;
  return skip;
}

}  // namespace ttl
