#include <gtest/gtest.h>

#include <vector>

#include "ttl/TtlReadingStateCore.h"

namespace {
using tta::engine::DayRecord;
using tta::engine::kDays;

DayRecord day(const uint16_t d, const uint16_t minutes, const uint16_t pages, const uint16_t articles) {
  DayRecord r;
  r.day = d;
  r.count[tta::engine::kMinutes] = minutes;
  r.count[tta::engine::kPages] = pages;
  r.count[tta::engine::kArticles] = articles;
  return r;
}

const DayRecord& at(const std::vector<DayRecord>& ring, const uint16_t d) { return ring[d % kDays]; }
}  // namespace

TEST(ReadingStateDays, YmdRoundTrip) {
  EXPECT_EQ(ttl::dayFromYmd("1970-01-01"), 0);
  EXPECT_EQ(ttl::ymdText(ttl::dayFromYmd("2026-12-23")), "2026-12-23");
  EXPECT_EQ(ttl::dayFromYmd("2026-02-30"), -1);
  EXPECT_EQ(ttl::dayFromYmd("2026-12-2"), -1);
  EXPECT_EQ(ttl::dayFromYmd("2026/12/23"), -1);
}

TEST(ReadingStateDays, OthersShareNeverDoubleCountsOnRepeatedSyncs) {
  const uint16_t today = static_cast<uint16_t>(ttl::dayFromYmd("2026-12-23"));
  std::vector<DayRecord> local(kDays);
  local[today % kDays] = day(today, 10, 20, 1);  // this device: 10 min, 20 pages, 1 article

  // Portal merged total: this device + another (5 min, 7 pages, 2 articles).
  std::vector<ttl::RemoteDay> merged = {{"2026-12-23", 15 * 60, 27, 3}, {"2026-12-22", 4 * 60, 6, 1}};
  std::vector<DayRecord> others;
  ttl::othersShare(merged, local.data(), local.size(), today, others);
  ASSERT_EQ(others.size(), 2u);

  std::vector<DayRecord> ring(kDays);
  for (const DayRecord& r : others) ring[r.day % kDays] = r;
  std::vector<DayRecord> shown;
  ttl::combineDays(local.data(), ring.data(), kDays, shown);
  EXPECT_EQ(at(shown, today).count[tta::engine::kMinutes], 15);
  EXPECT_EQ(at(shown, today).count[tta::engine::kPages], 27);
  EXPECT_EQ(at(shown, today).count[tta::engine::kArticles], 3);
  EXPECT_EQ(at(shown, today - 1).count[tta::engine::kMinutes], 4);  // only the other device read yesterday

  // Second sync, nothing changed: same share, same shown total.
  std::vector<DayRecord> again;
  ttl::othersShare(merged, local.data(), local.size(), today, again);
  std::vector<DayRecord> ring2(kDays);
  for (const DayRecord& r : again) ring2[r.day % kDays] = r;
  std::vector<DayRecord> shown2;
  ttl::combineDays(local.data(), ring2.data(), kDays, shown2);
  EXPECT_EQ(at(shown2, today).count[tta::engine::kMinutes], 15);
  EXPECT_EQ(at(shown2, today).count[tta::engine::kPages], 27);

  // This device reads 3 more pages before the next sync: shown grows by 3 only.
  local[today % kDays] = day(today, 10, 23, 1);
  ttl::combineDays(local.data(), ring2.data(), kDays, shown2);
  EXPECT_EQ(at(shown2, today).count[tta::engine::kPages], 30);
}

TEST(ReadingStateDays, MergedBelowLocalClampsToZero) {
  const uint16_t today = 20000;
  std::vector<DayRecord> local(kDays);
  local[today % kDays] = day(today, 30, 40, 5);
  std::vector<DayRecord> others;
  ttl::othersShare({{ttl::ymdText(today), 600, 10, 1}}, local.data(), local.size(), today, others);
  ASSERT_EQ(others.size(), 1u);
  EXPECT_EQ(others[0].count[tta::engine::kMinutes], 0);
  EXPECT_EQ(others[0].count[tta::engine::kPages], 0);
}

TEST(ReadingStateDays, HomeNumbersAcrossDevices) {
  const uint16_t today = 20500;
  std::vector<DayRecord> local(kDays);
  local[today % kDays] = day(today, 5, 2, 0);
  std::vector<DayRecord> others(kDays);
  others[(today - 1) % kDays] = day(today - 1, 12, 9, 3);
  others[(today - 2) % kDays] = day(today - 2, 8, 4, 1);
  std::vector<DayRecord> shown;
  ttl::combineDays(local.data(), others.data(), kDays, shown);
  const tta::engine::HomeNumbers n = tta::engine::homeNumbers(shown.data(), shown.size(), today);
  EXPECT_EQ(n.minutesToday, 5);
  EXPECT_EQ(n.streakDays, 3);  // today here, the two days before on the other device
  EXPECT_EQ(n.pagesWeek, 15);
  EXPECT_EQ(n.articlesWeek, 4);
}

TEST(ReadingStateContinue, NewestTimestampWins) {
  ttl::ContinueState remote;
  remote.fileName = "/TTL/Books/A.epub";
  remote.updatedAt = 1000;
  EXPECT_TRUE(ttl::remoteContinueNewer(remote, 999));
  EXPECT_FALSE(ttl::remoteContinueNewer(remote, 1000));
  EXPECT_FALSE(ttl::remoteContinueNewer(remote, 1001));
  EXPECT_TRUE(ttl::remoteContinueNewer(remote, 0));
  remote.fileName.clear();
  EXPECT_FALSE(ttl::remoteContinueNewer(remote, 0));
  remote.fileName = "/TTL/Books/A.epub";
  remote.updatedAt = 0;
  EXPECT_FALSE(ttl::remoteContinueNewer(remote, -1));
}

TEST(SkipCurrentItem, SkipOnlyAffectsTheCurrentItem) {
  ttl::SkipItemState s;
  EXPECT_FALSE(s.abortDownload(false));
  EXPECT_FALSE(s.takeSkip(false));

  s.request();
  EXPECT_TRUE(s.abortDownload(false));  // the running download stops
  EXPECT_TRUE(s.takeSkip(false));       // that item is skipped
  EXPECT_EQ(s.skipped, 1);
  EXPECT_FALSE(s.requested);  // the next item starts clean
  EXPECT_FALSE(s.abortDownload(false));
  EXPECT_FALSE(s.takeSkip(false));
  EXPECT_EQ(s.skipped, 1);
}

TEST(SkipCurrentItem, CancelWinsOverSkip) {
  ttl::SkipItemState s;
  s.request();
  EXPECT_TRUE(s.abortDownload(true));
  EXPECT_FALSE(s.takeSkip(true));
  EXPECT_FALSE(s.requested);
  EXPECT_EQ(s.skipped, 0);
}
