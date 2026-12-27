#include <gtest/gtest.h>

#include "apps/HomeLayout.h"
#include "ttl/TtlRollbackList.h"

using apps::homeEntryAt;
using apps::homeFocusCount;
using apps::homeGrid;
using apps::homeGridHit;
using apps::homeGridRect;
using apps::homeStepFocus;

TEST(Home0200, CircularNavigationWrapsThroughContinueReading) {
  const int count = homeFocusCount(true);
  ASSERT_EQ(count, 8);
  // Focus 0 is the card, 1 is News, 7 is Teeny Tiny Library.
  EXPECT_EQ(homeEntryAt(0, true), -1);
  EXPECT_EQ(homeEntryAt(1, true), 0);
  EXPECT_EQ(homeEntryAt(7, true), 6);
  EXPECT_EQ(homeStepFocus(1, count, -1), 0);  // Up from News -> Continue Reading
  EXPECT_EQ(homeStepFocus(0, count, -1), 7);  // Up from Continue Reading -> Teeny Tiny Library
  EXPECT_EQ(homeStepFocus(7, count, 1), 0);   // Down from Teeny Tiny Library -> Continue Reading
  int focus = 0;
  for (int i = 0; i < count; ++i) focus = homeStepFocus(focus, count, 1);
  EXPECT_EQ(focus, 0);
  for (int i = 0; i < count; ++i) focus = homeStepFocus(focus, count, -1);
  EXPECT_EQ(focus, 0);
}

TEST(Home0200, CircularNavigationWithoutCardWrapsEntries) {
  const int count = homeFocusCount(false);
  ASSERT_EQ(count, 7);
  EXPECT_EQ(homeEntryAt(0, false), 0);
  EXPECT_EQ(homeStepFocus(0, count, -1), 6);
  EXPECT_EQ(homeStepFocus(6, count, 1), 0);
}

TEST(Home0200, ProGridIsThreeThreeOneWithTtlCentered) {
  const auto grid = homeGrid(480, 244, 788);
  ASSERT_GT(grid.side, 100);
  const auto news = homeGridRect(grid, 480, 0);
  const auto blogs = homeGridRect(grid, 480, 1);
  const auto magazine = homeGridRect(grid, 480, 2);
  const auto library = homeGridRect(grid, 480, 3);
  const auto ttl = homeGridRect(grid, 480, 6);
  EXPECT_EQ(news.w, news.h);
  EXPECT_EQ(blogs.w, news.w);
  EXPECT_EQ(ttl.w, news.w);
  EXPECT_EQ(news.y, blogs.y);
  EXPECT_LT(news.x, blogs.x);
  EXPECT_LT(blogs.x, magazine.x);
  EXPECT_GT(library.y, news.y);
  EXPECT_GT(ttl.y, library.y);
  EXPECT_EQ(ttl.x, (480 - ttl.w) / 2);
  EXPECT_EQ(homeGridHit(grid, 480, news.x + news.w / 2, news.y + news.h / 2), 0);
  EXPECT_EQ(homeGridHit(grid, 480, blogs.x + 4, blogs.y + 4), 1);
  EXPECT_EQ(homeGridHit(grid, 480, magazine.x + magazine.w - 2, magazine.y + magazine.h - 2), 2);
  EXPECT_EQ(homeGridHit(grid, 480, ttl.x + ttl.w / 2, ttl.y + ttl.h / 2), 6);
  EXPECT_EQ(homeGridHit(grid, 480, 2, 2), -1);
  // Gap between News and Blogs is not a button.
  EXPECT_EQ(homeGridHit(grid, 480, news.x + news.w + 2, news.y + 10), -1);
}

TEST(Home0200, TtlHomeActionsStartTheRightJobs) {
  EXPECT_EQ(apps::ttlHomeActionJob(0), 1);  // One Sync
  EXPECT_EQ(apps::ttlHomeActionJob(1), 2);  // Check Firmware Update
  EXPECT_EQ(apps::ttlHomeActionJob(2), 5);  // Check App Updates, apps only
  EXPECT_EQ(apps::ttlHomeActionJob(3), 0);  // Rollback screen
  EXPECT_EQ(apps::homeStepFocus(0, apps::kTtlHomeActions, -1), 3);
  EXPECT_EQ(apps::homeStepFocus(3, apps::kTtlHomeActions, 1), 0);
}

TEST(Rollback0200, MissingVersionsIsEmptySuccess) {
  std::vector<ttl::TtlRollbackVersion> out;
  std::string error;
  EXPECT_TRUE(
      ttl::ttlParseRollbackVersions(R"({"version":"0.20.0","url":"https://example/x.bin"})", "0.20.0", out, error));
  EXPECT_TRUE(out.empty());
}

TEST(Rollback0200, ReadsVersionsAndDropsCurrentAndInvalid) {
  const std::string json = R"({
    "version": "0.20.0",
    "versions": [
      {"version": "0.20.0", "label": "Current", "date": "2026-12-27", "url": "https://cdn/cur.bin", "sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "size": 10},
      {"version": "v0.19.9", "label": "Stable", "date": "2026-12-23", "url": "https://cdn/199.bin", "sha256": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "size": 4200000},
      {"version": "0.19.8", "label": "Stable", "url": "https://cdn/198.bin", "sha256": "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc", "size": 4100000},
      {"version": "0.2.0", "label": "Safe fallback", "date": "2026-11-28", "url": "https://cdn/020.bin", "sha256": "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd", "size": 3000000},
      {"version": "0.19.7", "url": "ftp://bad", "sha256": "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "size": 1},
      {"version": "0.19.6", "url": "https://cdn/196.bin", "sha256": "short", "size": 1}
    ]
  })";
  std::vector<ttl::TtlRollbackVersion> out;
  std::string error;
  ASSERT_TRUE(ttl::ttlParseRollbackVersions(json, "0.20.0", out, error)) << error;
  ASSERT_EQ(out.size(), 3u);
  EXPECT_EQ(out[0].version, "0.19.9");
  EXPECT_EQ(out[0].label, "Stable");
  EXPECT_EQ(out[1].version, "0.19.8");
  EXPECT_EQ(out[2].version, "0.2.0");
  EXPECT_EQ(out[2].label, "Safe fallback");
  EXPECT_EQ(out[2].size, 3000000u);
}

TEST(Rollback0200, MalformedJsonFails) {
  std::vector<ttl::TtlRollbackVersion> out;
  std::string error;
  EXPECT_FALSE(ttl::ttlParseRollbackVersions("{\"versions\": [", "0.20.0", out, error));
  EXPECT_FALSE(error.empty());
}
