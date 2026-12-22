// Blogs 1.0.0 (host API v4) run on the real wasm with in-memory In/ and Out/ folders: the fetch
// queue and retention, the list view's index, the Home unread counts, the shared buttons and the Home widget.
#include <gtest/gtest.h>

#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "TtaFixtures.h"
#include "tta/TtaFetchPlan.h"
#include "tta/TtaHost.h"
#include "tta/TtaLimits.h"
#include "tta/TtaVm.h"

namespace {

std::map<std::string, std::string> gIn, gOut;
std::map<std::string, int32_t> gStore;
std::vector<std::string> gLog, gRows;
std::vector<int32_t> gRowCounts;
int32_t gInSize = 0, gFileCalls = 0;  // card checks per post, and every SD call (each one is a card open)
int32_t gFocus = -1, gSource = 0, gRow = 0, gOpenSource = -1, gRefresh = 0, gBadge = -1, gExit = 0;

std::string nameOf(tta::HostCall& c, const int32_t* a) {
  const char* s = c.span(a[0], a[1]);
  return s ? std::string(s, static_cast<size_t>(a[1])) : std::string();
}
int32_t sizeOf(const std::map<std::string, std::string>& files, const std::string& name) {
  const auto it = files.find(name);
  return it == files.end() ? -1 : static_cast<int32_t>(it->second.size());
}
int32_t readOf(const std::map<std::string, std::string>& files, tta::HostCall& c, const int32_t* a) {
  const auto it = files.find(nameOf(c, a));
  uint8_t* buf = c.bytes(a[3], a[4]);
  if (it == files.end() || !buf || a[2] < 0) return -1;
  if (static_cast<size_t>(a[2]) >= it->second.size()) return 0;
  const size_t n = std::min(static_cast<size_t>(a[4]), it->second.size() - static_cast<size_t>(a[2]));
  std::memcpy(buf, it->second.data() + a[2], n);
  return static_cast<int32_t>(n);
}
int32_t none(tta::HostCall&, const int32_t*) { return 0; }

const tta::HostImport kImports[] = {
    {"in_size", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       ++gInSize;
       ++gFileCalls;
       return sizeOf(gIn, nameOf(c, a));
     },
     0},
    {"in_read", "i(iiiii)", 5,
     [](tta::HostCall& c, const int32_t* a) {
       ++gFileCalls;
       return readOf(gIn, c, a);
     },
     0},
    {"out_size", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       ++gFileCalls;
       return sizeOf(gOut, nameOf(c, a));
     },
     0},
    {"out_read", "i(iiiii)", 5,
     [](tta::HostCall& c, const int32_t* a) {
       ++gFileCalls;
       return readOf(gOut, c, a);
     },
     0},
    {"out_write", "i(iiiii)", 5,
     [](tta::HostCall& c, const int32_t* a) {
       ++gFileCalls;
       const char* data = c.span(a[2], a[3]);
       if (!data || a[3] > static_cast<int32_t>(tta::kMaxOutFileBytes)) return -1;
       std::string& file = gOut[nameOf(c, a)];
       if (!a[4]) file.clear();
       file.append(data, static_cast<size_t>(a[3]));
       return 0;
     },
     0},
    {"store_get", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       const auto it = gStore.find(nameOf(c, a));
       return it == gStore.end() ? a[2] : it->second;
     },
     0},
    {"store_set", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       gStore[nameOf(c, a)] = a[2];
       return 0;
     },
     0},
    {"view_open", "i(iiii)", 4,
     [](tta::HostCall&, const int32_t* a) {
       gOpenSource = gSource = a[2];
       gRow = a[3];
       return 0;
     },
     0},
    {"view_get", "i(i)", 1,
     [](tta::HostCall&, const int32_t* a) {
       if (a[0] == 0) return sizeOf(gOut, "_index.tsv") > 0 ? 1 : 0;  // articles
       return a[0] == 1 ? gSource : a[0] == 3 ? gRow : 0;
     },
     0},
    {"view_refresh", "i()", 0,
     [](tta::HostCall&, const int32_t*) {
       ++gRefresh;
       return 0;
     },
     0},
    {"view_nav", "i(ii)", 2, none, 0},
    {"view_doc", "i()", 0, none, 0},
    {"view_show", "i()", 0, none, 0},
    {"exit", "i()", 0,
     [](tta::HostCall&, const int32_t*) {
       ++gExit;
       return 0;
     },
     0},
    {"ui_clear", "i()", 0, none, 0},
    {"ui_header", "i(ii)", 2, none, 0},
    {"ui_hints", "i(ii)", 2, none, 0},
    {"rows_show", "i()", 0, none, 0},
    {"badge_set", "i(i)", 1,
     [](tta::HostCall&, const int32_t* a) {
       gBadge = a[0];
       return 0;
     },
     0},
    {"rows_clear", "i()", 0,
     [](tta::HostCall&, const int32_t*) {
       gRows.clear();
       gRowCounts.clear();
       return 0;
     },
     0},
    {"rows_add", "i(iiiii)", 5,
     [](tta::HostCall& c, const int32_t* a) {
       const char* s = c.span(a[3], a[4]);
       if (!s || a[4] > 48) return -1;
       gRows.emplace_back((a[0] == 4 ? "# " : "") + std::string(s, static_cast<size_t>(a[4])));
       gRowCounts.push_back(a[1]);
       return static_cast<int32_t>(gRows.size()) - 1;
     },
     0},
    {"rows_get", "i(i)", 1, [](tta::HostCall&, const int32_t*) { return gFocus; }, 0},
    {"sync_log", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       gLog.push_back(nameOf(c, a));
       return 0;
     },
     0},
};

struct BlogsApp {
  tta::Vm vm;
  tta::HostState state;
  BlogsApp() {
    auto code = std::make_unique<uint8_t[]>(sizeof(kBlogsWasm));
    std::memcpy(code.get(), kBlogsWasm, sizeof(kBlogsWasm));
    EXPECT_TRUE(vm.load(std::move(code), sizeof(kBlogsWasm), tta::VmLimits{16 * 1024, 2 * 1024}, kImports,
                        std::size(kImports), 0xffff, &state))
        << vm.error();
  }
  void call(const char* name, const int32_t* args = nullptr, uint32_t count = 0) {
    int32_t result = 0;
    EXPECT_TRUE(vm.call(name, args, count, &result)) << vm.error();
  }
  void button(int32_t id, int32_t kind = 0) {
    const int32_t args[2] = {id, kind};
    call("tta_on_button", args, 2);
    call("tta_on_draw");
  }
  int32_t fetch(int32_t stage, int32_t status) {
    const int32_t args[2] = {stage, status};
    int32_t result = -99;
    EXPECT_TRUE(vm.call("tta_on_fetch", args, 2, &result)) << vm.error();
    return result;
  }
};

void reset() {
  gIn.clear();
  gOut.clear();
  gStore.clear();
  gLog.clear();
  gRows.clear();
  gRowCounts.clear();
  gFocus = -1;
  gInSize = gFileCalls = 0;
  gSource = gRow = gRefresh = gExit = 0;
  gOpenSource = gBadge = -1;
}

std::vector<tta::FetchLine> queue() {
  std::vector<tta::FetchLine> lines;
  std::istringstream in(gOut["_fetch.tsv"]);
  std::string text;
  while (std::getline(in, text)) {
    tta::FetchLine line;
    EXPECT_TRUE(tta::parseFetchLine(text, line)) << text;
    lines.push_back(line);
  }
  return lines;
}

const tta::FetchLine* find(const std::vector<tta::FetchLine>& lines, const std::string& name) {
  for (const auto& line : lines)
    if (line.name == name) return &line;
  return nullptr;
}

const std::string kRa = "\xE0\xAE\x8E\xE0\xAE\xB8\xE0\xAF\x8D. \xE0\xAE\xB0\xE0\xAE\xBE";  // Tamil blog name
std::string id(char c) { return std::string(19, '0') + c; }
std::string post(char c) { return "blog-" + id(c) + ".epub"; }

// Simon: a (on card, read), b (on card), c (new); S. Ra: d (new, admin), e (deleted before).
std::string list() {
  return "#ttl-blogs-v1\n" + id('a') + "\tSimon\tSimon\tai, llms\t100\tOld post\ten\t2026-12-01\n" + id('b') +
         "\tSimon\tJane\t\t200\tNew post\ten\t2026-12-09\n" + id('c') +
         "\tSimon\tSimon\tai\t300\tThe big news\ten\t2026-12-10\n" + id('d') + "\t" + kRa +
         "\tadmin\tnotes\t400\tTamil\tta\t2026-12-10\n" + id('e') + "\t" + kRa + "\t" + kRa +
         "\t\t500\tGone\tta\t2026-12-02\n";
}
void cardWithPosts() {
  gIn["blogs.tsv"] = list();
  gIn[post('a')] = std::string(100, 'x');
  gIn[post('b')] = std::string(200, 'x');
  gOut["read.txt"] = post('a') + "\n";
  gOut["_gone.tsv"] = id('e') + "\n" + id('z') + "\n";
}

}  // namespace

TEST(TtaBlogsApp, StageZeroQueuesTheBlogListAndAsksForTamilWhenTheIndexHasIt) {
  reset();
  BlogsApp app;
  EXPECT_EQ(app.fetch(0, tta::kFetchComplete), tta::kFetchRun);
  auto lines = queue();
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_EQ(lines[1].path, "/api/device/blogs");
  EXPECT_EQ(lines[1].name, "blogs.tsv");
  EXPECT_TRUE(lines[1].always);
  gOut["_index.tsv"] = post('d') + "\t" + kRa + "\tPosts\tTamil\tta\n";
  EXPECT_EQ(tta::fetchScript(app.fetch(0, tta::kFetchComplete)), tta::kFetchScriptTamil);
}

TEST(TtaBlogsApp, StageOneKeepsCardPostsQueuesNewOnesSkipsGoneAndPrunes) {
  reset();
  BlogsApp app;
  cardWithPosts();
  gStore["ixf"] = 5;
  EXPECT_EQ(app.fetch(1, tta::kFetchFailed), 0);  // no list: nothing queued
  gOut["_fetched.tsv"] = "blogs.tsv\tok\n";
  EXPECT_EQ(app.fetch(1, tta::kFetchComplete) & tta::kFetchRun, tta::kFetchRun);
  EXPECT_EQ(gStore["ixf"], -1);
  const auto lines = queue();
  const auto* old = find(lines, post('a'));
  ASSERT_NE(old, nullptr);
  EXPECT_EQ(old->expect, 100u);  // on the card: the engine skips it
  EXPECT_FALSE(old->hasCard());
  const auto* fresh = find(lines, post('c'));
  ASSERT_NE(fresh, nullptr);
  EXPECT_EQ(fresh->path, "/api/device/blogs/" + id('c'));
  EXPECT_EQ(fresh->expect, 300u);
  EXPECT_EQ(fresh->caption, "Simon");
  EXPECT_EQ(fresh->big, "news");
  EXPECT_NE(find(lines, post('d')), nullptr);
  EXPECT_EQ(find(lines, post('e')), nullptr);  // deleted: never fetched again
  EXPECT_EQ(lines.back().kind, 'P');
  EXPECT_EQ(lines.back().name, "blog-");
  EXPECT_EQ(gOut["_gone.tsv"], id('e') + "\n");  // ids the portal no longer lists are forgotten
  EXPECT_EQ(gLog.back(), "blogs posts=5 new=2 dropped=0");
}

TEST(TtaBlogsApp, PastThreeMegabytesTheOldestReadPostGoesFirstAndUnreadStays) {
  reset();
  BlogsApp app;
  const int32_t size = 500 * 1024;  // seven posts: 3.5 MB, over the 3 MB budget by less than one post
  std::string text = "#ttl-blogs-v1\n";
  for (char c = 'a'; c <= 'g'; ++c) {
    text += id(c) + "\tB\tB\t\t" + std::to_string(size) + "\t" + c + "\ten\t2026-12-0" + char('1' + (c - 'a')) + "\n";
    if (c != 'g') gIn[post(c)] = std::string(static_cast<size_t>(size), 'x');
  }
  gIn["blogs.tsv"] = text;
  gOut["read.txt"] = post('b') + "\n" + post('c') + "\n";  // a is unread and oldest
  gOut["_fetched.tsv"] = "blogs.tsv\tok\n";
  app.fetch(1, tta::kFetchComplete);
  const auto lines = queue();
  EXPECT_NE(find(lines, post('a')), nullptr);  // unread stays, even the oldest
  EXPECT_EQ(find(lines, post('b')), nullptr);  // the oldest read post makes room (pruned)
  EXPECT_NE(find(lines, post('c')), nullptr);  // only as many as needed
  EXPECT_NE(find(lines, post('g')), nullptr);  // the new post
  EXPECT_EQ(gOut["_gone.tsv"], id('b') + "\n");
  EXPECT_EQ(gLog.back(), "blogs posts=7 new=1 dropped=1");
}

TEST(TtaBlogsApp, IndexPutsAuthorAndCategoriesAfterTheTitle) {
  reset();
  BlogsApp app;
  cardWithPosts();
  gIn[post('d')] = "x";
  gIn[post('e')] = "x";  // deleted, still on the card until the next prune
  EXPECT_EQ(app.fetch(2, tta::kFetchComplete), 0);
  EXPECT_EQ(gOut["_index.tsv"], post('a') + "\tSimon\tPosts\tOld post \xC2\xB7 ai, llms\ten\n" + post('b') +
                                    "\tSimon\tPosts\tNew post \xC2\xB7 Jane\ten\n" + post('d') + "\t" + kRa +
                                    "\tPosts\tTamil \xC2\xB7 notes\tta\n");
  EXPECT_EQ(gStore["ixf"], static_cast<int32_t>(list().size()));
}

TEST(TtaBlogsApp, HomeShowsUnreadCountsReadingOnlyAndWritesTheWidget) {
  reset();
  cardWithPosts();
  gIn[post('d')] = "x";
  BlogsApp app;
  app.call("tta_init");         // builds the missing index, then Home
  ASSERT_EQ(gRows.size(), 3u);  // two blogs + the "Sync now" row at the bottom (0.19.6)
  EXPECT_EQ(gRows[0], "Simon");
  EXPECT_EQ(gRowCounts[0], 1);  // b unread, a read
  EXPECT_EQ(gRows[1], kRa);
  EXPECT_EQ(gRowCounts[1], 1);
  EXPECT_EQ(gBadge, 2);
  gBadge = -1;
  app.call("tta_on_exit");  // leaving the app refreshes the tile badge and the widget
  EXPECT_EQ(gBadge, 2);
  const std::string widget = gOut["_widget.txt"];
  EXPECT_TRUE(widget.rfind(post('b') + "\tSimon\tNew post", 0) == 0 ||
              widget.rfind(post('d') + "\t" + kRa + "\tTamil", 0) == 0)
      << widget;  // one of the two unread posts, with its index title
  EXPECT_EQ(widget.back(), '\n');

  gFocus = 0;
  app.button(1, 1);  // long Confirm on home opens Simon (no fetch)
  EXPECT_EQ(gRefresh, 0);
  EXPECT_EQ(gOpenSource, 0);
  EXPECT_EQ(gStore["m"], 1);

  gRow = 1;
  app.button(1, 1);  // long Confirm on a post: no menu
  EXPECT_EQ(gStore["m"], 1);
  EXPECT_EQ(gOut.count("keep.tsv"), 0u);

  app.button(2);  // Left: a page back, still in Simon
  EXPECT_EQ(gStore["m"], 1);
  app.button(6);  // Back: up to Home
  EXPECT_EQ(gStore["m"], 0);
  EXPECT_EQ(gExit, 0);
  app.button(6);  // Back on Home: leave
  EXPECT_EQ(gExit, 1);
}

// Raja's card (17 Dec 2026): 74 posts in the list, 24 of them failed in the last fetch, stage 2 deferred (stale
// index). 1.4.1 checked every failed post on the card in tta_init and ran past the 1 s budget on every open.
TEST(TtaBlogsApp, StaleIndexRebuildsFromFetchResultsWithNoCardCheckPerPost) {
  reset();
  std::string text = "#ttl-blogs-v1\n", results = "blogs.tsv\tok\n", oldIndex;
  const auto many = [](int i) { return "blog-p" + std::to_string(1000 + i) + ".epub"; };
  for (int i = 0; i < 74; ++i) {
    const std::string pid = "p" + std::to_string(1000 + i);
    text += pid + "\tBlog " + std::to_string(i % 22) + "\tA\t\t100\tPost " + std::to_string(i) + "\ten\t2026-12-10\n";
    const char* word = i < 40 ? "ok" : i < 50 ? "skip" : "error";
    results += many(i) + "\t" + word + "\n";
    if (i < 50) gIn[many(i)] = std::string(100, 'x');
    if (i >= 40 && i < 50) oldIndex += many(i) + "\tBlog\tPosts\tOld\ten\n";
  }
  gIn["blogs.tsv"] = text;
  gOut["_fetched.tsv"] = results;
  gOut["_index.tsv"] = oldIndex;
  gStore["ixf"] = -1;
  BlogsApp app;
  app.call("tta_init");
  EXPECT_EQ(gInSize, 2);  // the list size, before and after the rebuild: never a post
  EXPECT_LE(gFileCalls, 90) << "SD calls in tta_init";
  std::istringstream index(gOut["_index.tsv"]);
  int lines = 0;
  for (std::string row; std::getline(index, row);) ++lines;
  EXPECT_EQ(lines, 50);  // ok and skip; the 24 failed posts are not on the card
  EXPECT_EQ(gStore["ixf"], static_cast<int32_t>(text.size()));
  EXPECT_EQ(gRows.size(), 23u);  // 22 blogs + "Sync now"
  std::cout << "[ info ] tta_init SD calls with 74 posts: " << gFileCalls << "\n";
}

// Stage 1 deferred: the results name only the list. The posts the old index lists are still on the card.
TEST(TtaBlogsApp, ResultsWithoutPostsKeepTheOldIndexPostsWithNoCardCheck) {
  reset();
  cardWithPosts();
  gOut["_fetched.tsv"] = "blogs.tsv\tok\n";
  gOut["_index.tsv"] = post('a') + "\tSimon\tPosts\tOld post\ten\n" + post('b') + "\tSimon\tPosts\tNew post\ten\n";
  gStore["ixf"] = 1;  // stale
  BlogsApp app;
  app.call("tta_init");
  EXPECT_EQ(gInSize, 2);
  EXPECT_EQ(gOut["_index.tsv"], post('a') + "\tSimon\tPosts\tOld post \xC2\xB7 ai, llms\ten\n" + post('b') +
                                    "\tSimon\tPosts\tNew post \xC2\xB7 Jane\ten\n");
}
