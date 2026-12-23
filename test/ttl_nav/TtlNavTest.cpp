#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "apps/FeedSources.h"
#include "apps/HomePages.h"
#include "apps/NavPath.h"

using namespace apps;

namespace {
ttl::TtlDocIndexEntry entry(const char* file, const char* source) {
  ttl::TtlDocIndexEntry e;
  e.filename = file;
  e.source = source;
  e.title = file;
  return e;
}

bool allExist(const std::string&, const void*) { return true; }
bool noneExist(const std::string&, const void*) { return false; }
bool notB2(const std::string& file, const void*) { return file != "b2.epub"; }
}  // namespace

TEST(NavPath, PushPopKeepsOrderAndSelection) {
  NavStack stack{};
  navClear(stack);
  EXPECT_EQ(navTop(stack), nullptr);
  NavEntry out;
  EXPECT_FALSE(navPop(stack, out));
  navPush(stack, NavEntry{NavScreen::AppHome, 0, 0, 0});
  navPush(stack, NavEntry{NavScreen::HomeBlogs, 1, 3, 3});
  ASSERT_NE(navTop(stack), nullptr);
  EXPECT_EQ(navTop(stack)->screen, NavScreen::HomeBlogs);
  ASSERT_TRUE(navPop(stack, out));
  EXPECT_EQ(out.screen, NavScreen::HomeBlogs);
  EXPECT_EQ(out.app, 1);
  EXPECT_EQ(out.row, 3);
  ASSERT_TRUE(navPop(stack, out));
  EXPECT_EQ(out.screen, NavScreen::AppHome);
  EXPECT_FALSE(navPop(stack, out));
}

TEST(NavPath, GarbageRtcMemoryIsEmptyAndDepthIsCapped) {
  NavStack stack{};
  stack.magic = 0x12345678;
  stack.depth = 200;
  EXPECT_EQ(navTop(stack), nullptr);
  for (int i = 0; i < kNavDepth + 3; ++i) navPush(stack, NavEntry{NavScreen::HomeNews, 0, 0, static_cast<uint8_t>(i)});
  EXPECT_EQ(stack.depth, kNavDepth);
  ASSERT_NE(navTop(stack), nullptr);
  EXPECT_EQ(navTop(stack)->row, kNavDepth + 2);
}

TEST(NavPath, AppNumbers) {
  EXPECT_EQ(navAppOf("blogs"), 1);
  EXPECT_EQ(navAppOf("news"), 0);
  EXPECT_STREQ(navAppId(1), "blogs");
  EXPECT_STREQ(navAppId(0), "news");
  EXPECT_TRUE(isFeedApp("news"));
  EXPECT_TRUE(isFeedApp("blogs"));
  EXPECT_FALSE(isFeedApp("lab"));
}

TEST(FeedApps, GenericFeedAppFlag) {
  // News and Blogs stay feed apps without the manifest flag (already-installed builds).
  EXPECT_TRUE(feedAppFrom("news", false));
  EXPECT_TRUE(feedAppFrom("blogs", false));
  // Any other app is a feed app only when its manifest says "feedApp": true.
  EXPECT_TRUE(feedAppFrom("magazine", true));
  EXPECT_FALSE(feedAppFrom("magazine", false));
  EXPECT_FALSE(feedAppFrom("lab", false));
  // Host build: no card, so an unflagged app reads as a non-feed app.
  EXPECT_FALSE(isFeedApp("magazine"));
  noteFeedApp("magazine", true);
  EXPECT_TRUE(isFeedApp("magazine"));
  noteFeedApp("lab", false);
  EXPECT_FALSE(isFeedApp("magazine"));  // the note is for another app: looked up again
  EXPECT_FALSE(isFeedApp("lab"));
}

TEST(HomePages, FourPagesLeftToRightWithoutWrap) {
  EXPECT_EQ(static_cast<int>(HomePage::Menu), 0);
  EXPECT_EQ(static_cast<int>(HomePage::Reading), 1);
  EXPECT_EQ(static_cast<int>(HomePage::News), 2);
  EXPECT_EQ(static_cast<int>(HomePage::Blogs), 3);
  EXPECT_EQ(kHomePages, 4);
  EXPECT_EQ(pageAfterHold(HomePage::Reading, false), HomePage::Menu);
  EXPECT_EQ(pageAfterHold(HomePage::Reading, true), HomePage::News);
  EXPECT_EQ(pageAfterHold(HomePage::News, true), HomePage::Blogs);
  EXPECT_EQ(pageAfterHold(HomePage::Blogs, true), HomePage::Blogs);
  EXPECT_EQ(pageAfterHold(HomePage::Menu, false), HomePage::Menu);
  EXPECT_EQ(pageAfterHold(HomePage::Blogs, false), HomePage::News);
}

TEST(FeedSources, GroupsInFirstSeenOrderWithUnreadCounts) {
  const std::vector<ttl::TtlDocIndexEntry> entries = {entry("a1.epub", "BBC"), entry("t1.epub", "BBC Tamil"),
                                                      entry("a2.epub", "BBC"), entry("s1.epub", "Sportstar")};
  std::vector<FeedSource> sources;
  feedSourcesFrom(entries, {"a1.epub", "t1.epub"}, sources);
  ASSERT_EQ(sources.size(), 3u);
  EXPECT_EQ(sources[0].name, "BBC");
  EXPECT_EQ(sources[0].unread, 1);
  EXPECT_EQ(sources[0].total, 2);
  EXPECT_EQ(sources[1].name, "BBC Tamil");
  EXPECT_EQ(sources[1].unread, 0);
  EXPECT_EQ(sources[2].name, "Sportstar");
  EXPECT_EQ(sources[2].unread, 1);
}

TEST(FeedSources, NextUnreadStaysInTheSameSourceAndSkipsReadOrMissing) {
  const std::vector<ttl::TtlDocIndexEntry> entries = {entry("b1.epub", "BBC"), entry("r1.epub", "Reuters"),
                                                      entry("b2.epub", "BBC"), entry("b3.epub", "BBC"),
                                                      entry("b4.epub", "BBC"), entry("r2.epub", "Reuters")};
  // b2 missing on the card, b3 read: b4 is next.
  NextArticle next = nextUnreadInSource(entries, {"b3.epub"}, "b1.epub", notB2, nullptr);
  ASSERT_TRUE(next.found);
  EXPECT_EQ(next.file, "b4.epub");
  EXPECT_EQ(next.source, 0);
  EXPECT_EQ(next.row, 3);
  // Nothing unread after r1 in Reuters: not found (never wraps, never leaves the source).
  next = nextUnreadInSource(entries, {"r2.epub"}, "r1.epub", allExist, nullptr);
  EXPECT_FALSE(next.found);
  // Every later file missing.
  next = nextUnreadInSource(entries, {}, "b1.epub", noneExist, nullptr);
  EXPECT_FALSE(next.found);
  // Unknown current article.
  next = nextUnreadInSource(entries, {}, "zz.epub", allExist, nullptr);
  EXPECT_FALSE(next.found);
}

TEST(FeedSources, NextUnreadRowCountsSectionHeadings) {
  std::vector<ttl::TtlDocIndexEntry> entries = {entry("b1.epub", "BBC"), entry("b2.epub", "BBC")};
  entries[0].section = "World";
  entries[1].section = "India";
  const NextArticle next = nextUnreadInSource(entries, {}, "b1.epub", allExist, nullptr);
  ASSERT_TRUE(next.found);
  EXPECT_EQ(next.file, "b2.epub");
  EXPECT_EQ(next.row, 3);  // World, b1, India, b2
}
