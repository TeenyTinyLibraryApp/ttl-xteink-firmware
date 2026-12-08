#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "tta/TtaRows.h"
#include "tta/TtaSyncPlan.h"
#include "tta/engine/EngineCore.h"

using namespace tta::engine;

TEST(TtaEngine, LocalDayAndTime) {
  // 2026-12-08 18:30:00 UTC = 2026-12-09 00:00 IST.
  constexpr int64_t kEpoch = 1796754600;
  EXPECT_EQ(localDay(kEpoch, 0) + 1, localDay(kEpoch, 330));
  EXPECT_EQ(localDay(0, 330), -1);
  EXPECT_EQ(timeField(kEpoch, 330, 3), 20261209);
  EXPECT_EQ(timeField(kEpoch, 0, 3), 20261208);
  EXPECT_EQ(timeField(kEpoch, 330, 1), 0);
  EXPECT_EQ(timeField(kEpoch, 330, 2), 2);  // Wednesday
  EXPECT_EQ(timeField(kEpoch, 330, 4), static_cast<int32_t>(kEpoch));
  EXPECT_EQ(timeField(0, 330, 0), -1);
  EXPECT_EQ(timeField(kEpoch, 330, 9), -1);
  EXPECT_EQ(ymd(0), 19700101);
  EXPECT_EQ(ymd(11016), 20000229);
}

TEST(TtaEngine, DayRecordRollsAndSaturates) {
  DayRecord r;
  EXPECT_TRUE(addTo(r, 100, kPages, 3));
  EXPECT_TRUE(addTo(r, 100, kPages, 2));
  EXPECT_EQ(r.count[kPages], 5);
  EXPECT_FALSE(addTo(r, 99, kPages, 1));  // older day: slot moved on
  EXPECT_TRUE(addTo(r, 101, kArticles, 1));
  EXPECT_EQ(r.day, 101);
  EXPECT_EQ(r.count[kPages], 0);
  EXPECT_TRUE(addTo(r, 101, kMinutes, 70000));
  EXPECT_EQ(r.count[kMinutes], 65535);
  EXPECT_FALSE(addTo(r, 101, kStatCount, 1));
}

TEST(TtaEngine, SessionLines) {
  Session s;
  ASSERT_TRUE(parseSession(
      R"({"doc":"0123456789abcdef0123456789abcdef","start":1796700000,"secs":125,"tz":330,"from":9800,"to":10000,"title":"T","path":"/a.epub"})",
      s));
  EXPECT_EQ(s.seconds, 125u);
  EXPECT_EQ(s.tzMinutes, 330);
  EXPECT_TRUE(finishedBook(s));
  Session again = s;
  again.from = 10000;
  EXPECT_FALSE(finishedBook(again));  // re-opened at the end screen
  EXPECT_FALSE(parseSession(R"({"doc":"x","start":0})", s));
  EXPECT_FALSE(parseSession("{\"doc\":\"x\",\"sta", s));  // unfinished last line
  EXPECT_FALSE(parseSession("", s));
}

TEST(TtaEngine, StatsTsv) {
  DayRecord records[3] = {};
  addTo(records[0], 20431, kPages, 12);  // 2025-12-09
  addTo(records[1], 20430, kArticles, 2);
  records[2].day = 20429;  // all zero: left out
  EXPECT_EQ(statsTsv(records, 3), "2025-12-08\t0\t2\t0\t0\t0\t0\n2025-12-09\t12\t0\t0\t0\t0\t0\n");
  EXPECT_NE(fnv1a("a", 1), fnv1a("b", 1));
}

TEST(TtaRows, ChecklistCounterProgress) {
  tta::Rows rows;
  EXPECT_EQ(rows.focus(), -1);
  EXPECT_EQ(rows.add(tta::kRowHeader, 0, 0, "Today", 5), 0);
  EXPECT_EQ(rows.add(tta::kRowCheck, 0, 0, "Walk", 4), 1);
  EXPECT_EQ(rows.add(tta::kRowCounter, 3, 5, "Pages", 5), 2);
  EXPECT_EQ(rows.add(tta::kRowProgress, 12, 20, "Read", 4), 3);
  EXPECT_EQ(rows.add(tta::kRowText, 0, 0, "Synced", 6), 4);
  EXPECT_EQ(rows.add(9, 0, 0, "x", 1), -1);
  EXPECT_EQ(rows.focus(), 1);  // first selectable row
  rows.move(-1);
  EXPECT_EQ(rows.focus(), 3);  // wraps, skips header and text
  rows.move(1);
  EXPECT_EQ(rows.focus(), 1);
  EXPECT_TRUE(rows.set(1, 1, 0));
  EXPECT_FALSE(rows.set(7, 1, 0));
  EXPECT_EQ(rows.label(1), "[x] Walk");
  EXPECT_EQ(rows.label(2), "Pages  3/5");
  EXPECT_EQ(rows.label(3), "Read  [######----] 12/20");
  EXPECT_EQ(rows.label(0), "Today");
  rows.clear();
  EXPECT_EQ(rows.size(), 0);
  const std::string longText(49, 'a');
  EXPECT_EQ(rows.add(tta::kRowText, 0, 0, longText.data(), longText.size()), -1);
}

TEST(TtaSync, InFilesAndTimezone) {
  const std::string sha(64, 'a');
  const std::string json =
      R"({"tz_offset_min":330,"apps":[{"id":"habits","desired":"install","build":1,"size":10,"sha256":")" + sha +
      R"(","in":[{"name":"habits.tsv","size":40,"sha256":")" + sha + R"("},{"name":"../x","size":1,"sha256":")" + sha +
      R"("},{"name":"big","size":99999,"sha256":")" + sha +
      R"("}]},{"id":"news","desired":"install","build":4,"size":10,"sha256":")" + sha + R"("}]})";
  std::vector<tta::WantedApp> apps;
  int32_t tz = 0;
  ASSERT_TRUE(tta::parseWantedApps(json, apps, &tz));
  EXPECT_EQ(tz, 330);
  ASSERT_EQ(apps.size(), 2u);
  EXPECT_TRUE(apps[0].hasIn);
  ASSERT_EQ(apps[0].in.size(), 1u);
  EXPECT_EQ(apps[0].in[0].name, "habits.tsv");
  EXPECT_FALSE(apps[1].hasIn);  // no "in": an older portal, In/ left alone
  ASSERT_TRUE(tta::parseWantedApps(R"({"apps":[]})", apps, &tz));
  EXPECT_EQ(tz, tta::kNoTimezone);
  EXPECT_EQ(tta::appInUrl("https://s", "habits", "habits.tsv"), "https://s/api/device/apps/habits/in?name=habits.tsv");
}
