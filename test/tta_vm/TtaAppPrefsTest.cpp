// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include <gtest/gtest.h>

#include <vector>

#include "apps/AppIconBits.h"
#include "apps/AppPrefs.h"
#include "tta/TtaManifest.h"
#include "tta/engine/EngineCore.h"

TEST(AppPrefs, RoundTripsAndDefaults) {
  apps::AppPrefs prefs;
  ASSERT_NE(apps::prefOf(prefs, "news"), nullptr);
  EXPECT_TRUE(prefs[0].sync);
  ASSERT_TRUE(apps::setBadge(prefs, "news", 12, /*persistent=*/true, 900));
  apps::forgetApp(prefs, "lab", /*markRemoved=*/true);
  const std::string text = apps::formatPrefs(prefs);
  EXPECT_EQ(text, "#ttl-apps-v1\nnews\t0\t1\t12\t0\t0\t1\nlab\t0\t1\t0\t0\t1\t1\n");
  const apps::AppPrefs back = apps::parsePrefs(text);
  ASSERT_EQ(back.size(), 2u);
  EXPECT_EQ(apps::formatPrefs(back), text);
  EXPECT_TRUE(apps::findPref(back, "lab")->removed);
}

TEST(AppPrefs, BadFilesMeanDefaults) {
  EXPECT_TRUE(apps::parsePrefs("").empty());
  EXPECT_TRUE(apps::parsePrefs("news\t1\t1\t0\t0\t0\n").empty());  // no header
  const apps::AppPrefs prefs =
      apps::parsePrefs("#ttl-apps-v1\r\nBad Id\t1\nnews\t9\tx\t500\t-1\na\t2\nb\t2\nnews\t1\nshort\n");
  ASSERT_EQ(prefs.size(), 4u);  // bad id and the duplicate dropped
  EXPECT_TRUE(prefs[0].sync);
  EXPECT_EQ(prefs[0].badge, 0);
}

TEST(AppPrefs, RetiredPinColumnIsReadAndWrittenAsZero) {
  apps::AppPrefs prefs = apps::parsePrefs("#ttl-apps-v1\nnews\t1\t1\t0\t0\t0\t1\nblogs\t2\t0\t0\t0\t0\t1\n");
  ASSERT_EQ(prefs.size(), 2u);  // 0.17.1 files with pins still load
  EXPECT_FALSE(prefs[1].sync);
  EXPECT_EQ(apps::formatPrefs(prefs), "#ttl-apps-v1\nnews\t0\t1\t0\t0\t0\t1\nblogs\t0\t0\t0\t0\t0\t1\n");
  apps::forgetApp(prefs, "news", /*markRemoved=*/false);  // uninstalled by sync: the row goes
  EXPECT_EQ(apps::findPref(prefs, "news"), nullptr);
}

TEST(AppPrefs, BadgesAreDayScopedUnlessACount) {
  apps::AppPrefs prefs;
  EXPECT_TRUE(apps::setBadge(prefs, "habit", 3, false, 100));
  EXPECT_FALSE(apps::setBadge(prefs, "habit", 3, false, 100));  // unchanged: no write
  const apps::AppPref& habit = *apps::findPref(prefs, "habit");
  EXPECT_EQ(apps::shownBadge(habit, 100), 3);
  EXPECT_EQ(apps::shownBadge(habit, 101), 0);
  EXPECT_FALSE(apps::setBadge(prefs, "lab", 1, false, 0));  // clock unknown: nothing to show it on
  EXPECT_TRUE(apps::setBadge(prefs, "news", 250, true, 0));
  EXPECT_EQ(apps::shownBadge(*apps::findPref(prefs, "news"), 555), 99);
}

TEST(AppPrefs, ManifestBadgeCountAndBack) {
  tta::Manifest m;
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"news","badge":"count","back":"app"})", m));
  EXPECT_TRUE(m.badgeCount);
  EXPECT_TRUE(m.backInApp);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"habit"})", m));
  EXPECT_FALSE(m.badgeCount);
  EXPECT_FALSE(m.backInApp);
}

TEST(AppPrefs, WidgetToggleDefaultsOnAndReadsOldFiles) {
  apps::AppPrefs prefs = apps::parsePrefs("#ttl-apps-v1\nnews\t1\t1\t0\t0\t0\nblogs\t0\t1\t0\t0\t0\t0\n");
  ASSERT_EQ(prefs.size(), 2u);
  EXPECT_TRUE(prefs[0].widget);  // 0.14.0 line: six fields
  EXPECT_FALSE(prefs[1].widget);
  EXPECT_EQ(apps::formatPrefs(prefs), "#ttl-apps-v1\nnews\t0\t1\t0\t0\t0\t1\nblogs\t0\t1\t0\t0\t0\t0\n");
}

TEST(AppPrefs, WidgetLine) {
  apps::WidgetLine line;
  ASSERT_TRUE(apps::parseWidgetLine("news-a2.epub\tTwo \xE0\xAE\x85\n", line));
  EXPECT_EQ(line.doc, "news-a2.epub");
  EXPECT_EQ(line.title, "Two \xE0\xAE\x85");
  EXPECT_FALSE(apps::parseWidgetLine("", line));                  // nothing unread
  EXPECT_FALSE(apps::parseWidgetLine("../x.epub\tBad\n", line));  // unsafe file name
  EXPECT_FALSE(apps::parseWidgetLine("news-a2.epub\t\n", line));  // no title
}

TEST(AppPrefs, WidgetLineCutMidLetterDropsTheHalfLetter) {
  apps::WidgetLine line;
  const std::string tamil = "\xE0\xAE\xA4\xE0\xAE\xAE";   // two Tamil letters
  const std::string whole = "b-1.epub\t" + tamil + "\n";  // line views into it
  ASSERT_TRUE(apps::parseWidgetLine(whole, line));
  EXPECT_EQ(line.title, tamil);
  const std::string cut = "b-1.epub\t" + tamil.substr(0, 4);  // the file's head ended inside letter 2
  ASSERT_TRUE(apps::parseWidgetLine(cut, line));
  EXPECT_EQ(line.title, tamil.substr(0, 3));
}

TEST(AppIconBits, UprightTurnsTheDrawIconLayoutBack) {
  // pack-tta.py: art pixel (y, x) is packed at row 31 - x, column y.
  uint8_t packed[apps::kIconBytes];
  uint8_t upright[apps::kIconBytes];
  std::fill(std::begin(packed), std::end(packed), 0xFF);
  const int y = 3, x = 10;
  const int row = 31 - x, col = y;
  packed[row * 4 + col / 8] &= static_cast<uint8_t>(~(0x80 >> (col % 8)));
  apps::uprightIcon(packed, upright);
  for (int i = 0; i < 128; ++i) {
    const uint8_t want = i == y * 4 + x / 8 ? static_cast<uint8_t>(~(0x80 >> (x % 8))) : 0xFF;
    EXPECT_EQ(upright[i], want) << i;
  }
}

TEST(AppPrefs, WidgetLineReadsTheSourceAndStillReadsTheOldFormat) {
  apps::WidgetLine line;
  const std::string withSource = "b-1.epub\tSimon\tNew post\n";
  ASSERT_TRUE(apps::parseWidgetLine(withSource, line));
  EXPECT_EQ(line.doc, "b-1.epub");
  EXPECT_EQ(line.source, "Simon");
  EXPECT_EQ(line.title, "New post");
  const std::string old = "news-a2.epub\tTwo\n";  // News / Blogs before 0.17.1
  ASSERT_TRUE(apps::parseWidgetLine(old, line));
  EXPECT_EQ(line.source, "");
  EXPECT_EQ(line.title, "Two");
}

TEST(AppPrefs, WidgetLineReadsTheProgressOfAPartReadArticle) {
  apps::WidgetLine line;
  ASSERT_TRUE(apps::parseWidgetLine("b-1.epub\tSimon\tNew post\t42\n", line));  // News 2.3.0 / Blogs 1.3.0
  EXPECT_EQ(line.source, "Simon");
  EXPECT_EQ(line.title, "New post");
  EXPECT_EQ(line.progress, 42);
  ASSERT_TRUE(apps::parseWidgetLine("b-1.epub\tSimon\tNew post\n", line));  // a random pick: no progress
  EXPECT_EQ(line.progress, 0);
  ASSERT_TRUE(apps::parseWidgetLine("b-1.epub\tSimon\tNew post\t100\n", line));  // finished: not part-read
  EXPECT_EQ(line.progress, 0);
  ASSERT_TRUE(apps::parseWidgetLine("news-a2.epub\tTwo\n", line));  // the oldest format
  EXPECT_EQ(line.progress, 0);
}

TEST(EngineHomeNumbers, MinutesStreakAndSevenDays) {
  std::vector<tta::engine::DayRecord> ring(tta::engine::kDays);
  const auto put = [&ring](uint16_t day, uint16_t pages, uint16_t articles, uint16_t minutes) {
    tta::engine::DayRecord& r = ring[day % ring.size()];
    r = tta::engine::DayRecord{};
    r.day = day;
    r.count[tta::engine::kPages] = pages;
    r.count[tta::engine::kArticles] = articles;
    r.count[tta::engine::kMinutes] = minutes;
  };
  EXPECT_EQ(tta::engine::homeNumbers(ring.data(), ring.size(), 0).streakDays, 0);  // clock unknown
  put(100, 10, 1, 20);
  put(99, 5, 0, 7);
  put(98, 0, 2, 3);
  put(96, 40, 0, 50);  // 97 missing: the streak stops there
  put(90, 99, 9, 99);  // 10 days ago: outside the 7 days
  tta::engine::HomeNumbers n = tta::engine::homeNumbers(ring.data(), ring.size(), 100);
  EXPECT_EQ(n.minutesToday, 20);
  EXPECT_EQ(n.streakDays, 3);
  EXPECT_EQ(n.pagesWeek, 55u);
  EXPECT_EQ(n.articlesWeek, 3u);
  n = tta::engine::homeNumbers(ring.data(), ring.size(), 101);  // nothing read yet today: yesterday's streak holds
  EXPECT_EQ(n.minutesToday, 0);
  EXPECT_EQ(n.streakDays, 3);
  ring[(100 + 64) % ring.size()].day = 36;  // a stale slot (another day) counts for nothing
  EXPECT_EQ(tta::engine::homeNumbers(ring.data(), ring.size(), 164).streakDays, 0);
}

TEST(AppPrefs, OneSyncFetchAppsIncludesAllEnabledFetchApps) {
  const std::vector<apps::FetchAppCandidate> installed = {
      {"news", true},
      {"blogs", true},
      {"habit", false},
      {"lab", true},
  };
  // Defaults: both news and blogs (and lab) are included; non-fetch habit is excluded.
  apps::AppPrefs prefs;
  EXPECT_EQ(apps::oneSyncFetchApps(installed, prefs), (std::vector<std::string>{"news", "blogs", "lab"}));

  // Disabling one app's In One Sync toggle excludes only that app; removing excludes it too.
  apps::prefOf(prefs, "lab")->sync = false;
  apps::forgetApp(prefs, "blogs", /*markRemoved=*/true);
  EXPECT_EQ(apps::oneSyncFetchApps(installed, prefs), (std::vector<std::string>{"news"}));

  // Re-enabling blogs (not removed) brings both news and blogs back in order.
  apps::prefOf(prefs, "blogs")->removed = false;
  apps::prefOf(prefs, "blogs")->sync = true;
  EXPECT_EQ(apps::oneSyncFetchApps(installed, prefs), (std::vector<std::string>{"news", "blogs"}));
}
