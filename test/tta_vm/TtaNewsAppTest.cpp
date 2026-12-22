// News 2.0.0 (host API v4) run on the real wasm with in-memory In/ and Out/ folders, plus the
// generic fetch-queue rules (tta/TtaFetchPlan) the firmware runs it with.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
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
std::vector<std::string> gLog;
std::string gViewIndex, gHeader, gHints;
std::vector<std::string> gRows;
std::vector<int32_t> gRowCounts;
std::vector<std::pair<int32_t, int32_t>> gNavs;
int32_t gFocus = -1, gSource = 0, gRow = 0, gRefresh = 0, gBadge = -1, gDocs = 0, gExit = 0;

std::string nameOf(tta::HostCall& c, const int32_t* a) {
  const char* s = c.span(a[0], a[1]);
  return s ? std::string(s, static_cast<size_t>(a[1])) : std::string();
}
std::string nameOf2(tta::HostCall& c, int32_t ptr, int32_t len) {
  const char* s = c.span(ptr, len);
  return s ? std::string(s, static_cast<size_t>(len)) : std::string();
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

const tta::HostImport kImports[] = {
    {"in_size", "i(ii)", 2, [](tta::HostCall& c, const int32_t* a) { return sizeOf(gIn, nameOf(c, a)); }, 0},
    {"in_read", "i(iiiii)", 5, [](tta::HostCall& c, const int32_t* a) { return readOf(gIn, c, a); }, 0},
    {"out_size", "i(ii)", 2, [](tta::HostCall& c, const int32_t* a) { return sizeOf(gOut, nameOf(c, a)); }, 0},
    {"out_read", "i(iiiii)", 5, [](tta::HostCall& c, const int32_t* a) { return readOf(gOut, c, a); }, 0},
    {"out_write", "i(iiiii)", 5,
     [](tta::HostCall& c, const int32_t* a) {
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
     [](tta::HostCall& c, const int32_t* a) {
       gViewIndex = nameOf(c, a);
       return 0;
     },
     0},
    {"out_remove", "i(ii)", 2, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
    {"view_get", "i(i)", 1,
     [](tta::HostCall&, const int32_t* a) {
       if (a[0] == 0) return gOut["_index.tsv"].empty() ? 0 : 1;  // articles
       return a[0] == 1 ? gSource : a[0] == 3 ? gRow : 0;
     },
     0},
    {"view_refresh", "i()", 0,
     [](tta::HostCall&, const int32_t*) {
       ++gRefresh;
       return 0;
     },
     0},
    {"view_nav", "i(ii)", 2,
     [](tta::HostCall&, const int32_t* a) {
       gNavs.emplace_back(a[0], a[1]);
       return 0;
     },
     0},
    {"view_doc", "i()", 0,
     [](tta::HostCall&, const int32_t*) {
       ++gDocs;
       return 0;
     },
     0},
    {"view_show", "i()", 0, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
    {"exit", "i()", 0,
     [](tta::HostCall&, const int32_t*) {
       ++gExit;
       return 0;
     },
     0},
    {"ui_clear", "i()", 0, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
    {"ui_header", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       gHeader = nameOf(c, a);
       return 0;
     },
     0},
    {"ui_hints", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       gHints = nameOf(c, a);
       return 0;
     },
     0},
    {"rows_show", "i()", 0, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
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
       gRows.emplace_back((a[0] == 4 ? "# " : "") + nameOf2(c, a[3], a[4]));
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

struct NewsApp {
  tta::Vm vm;
  tta::HostState state;
  NewsApp() {
    auto code = std::make_unique<uint8_t[]>(sizeof(kNewsWasm));
    std::memcpy(code.get(), kNewsWasm, sizeof(kNewsWasm));
    EXPECT_TRUE(vm.load(std::move(code), sizeof(kNewsWasm), tta::VmLimits{16 * 1024, 2 * 1024}, kImports,
                        std::size(kImports), 0xffff, &state))
        << vm.error();
  }
  void init() {
    int32_t result = 0;
    EXPECT_TRUE(vm.call("tta_init", nullptr, 0, &result)) << vm.error();
  }
  void call(const char* name) {
    int32_t result = 0;
    EXPECT_TRUE(vm.call(name, nullptr, 0, &result)) << vm.error();
  }
  void button(int32_t id, int32_t kind = 0) {
    const int32_t args[2] = {id, kind};
    int32_t result = 0;
    EXPECT_TRUE(vm.call("tta_on_button", args, 2, &result)) << vm.error();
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
  gNavs.clear();
  gFocus = -1;
  gSource = gRow = gRefresh = gDocs = gExit = 0;
  gBadge = -1;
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

const std::string kTamilTitle =
    "\xE0\xAE\xAA\xE0\xAF\x81\xE0\xAE\xB2\xE0\xAE\xBF \xE0\xAE\x95\xE0\xAF\x87\xE0\xAE\xAE\xE0\xAE\xB0\xE0\xAE\xBE";

std::string feed() {
  return "#ttl-news-v1\n"
         "a1\tBBC News\tWorld\t1200\tTHREE WEEKS OF HELL\ten\tbbc:7\n"
         "a2\tBBC News\t\t900\tNvidia shares fall further as Huang's affair delays financial filing\ten\tbbc:7\n"
         "t1\tBBC Tamil\tTop\t800\t" +
         kTamilTitle +
         "\tta\tbbc-tamil:3\n"
         "x9\t\tTech\t0\t2027 - Lucid Gravity\n";
}

}  // namespace

TEST(TtaNewsApp, StageZeroQueuesTheNewsListAndAsksForTamilWhenTheListHasIt) {
  reset();
  NewsApp app;
  EXPECT_EQ(app.fetch(0, tta::kFetchComplete), tta::kFetchRun);
  auto lines = queue();
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_EQ(lines[0].kind, 'T');
  EXPECT_EQ(lines[0].name, "Newspaper");
  EXPECT_EQ(lines[1].path, "/api/device/news?format=tsv");
  EXPECT_EQ(lines[1].name, "feed.tsv");
  EXPECT_TRUE(lines[1].always);
  EXPECT_FALSE(lines[1].hasCard());  // the list itself shows no card

  gIn["news-index.tsv"] = "news-a.epub\tBBC Tamil\tTop\t" + kTamilTitle + "\tta\n";  // a 1.x list
  EXPECT_EQ(tta::fetchScript(app.fetch(0, tta::kFetchComplete)), tta::kFetchScriptTamil);
  gStore["ix"] = 1;
  gOut["_index.tsv"] = "news-a.epub\tBBC\tTop\tHello\ten\n";
  EXPECT_EQ(app.fetch(0, tta::kFetchComplete), tta::kFetchRun);
  gOut["_index.tsv"] += "news-b.epub\tBBC\tTop\tHi\tta\n";
  EXPECT_EQ(tta::fetchScript(app.fetch(0, tta::kFetchComplete)), tta::kFetchScriptTamil);
}

TEST(TtaNewsApp, StageOneQueuesArticlesWithTheNewspaperHeadlineLogosAndPrunes) {
  reset();
  NewsApp app;
  gIn["feed.tsv"] = feed();
  gOut["_fetched.tsv"] = "feed.tsv\tok\n";
  EXPECT_EQ(app.fetch(1, tta::kFetchComplete) & tta::kFetchRun,
            tta::kFetchRun);  // the Tamil feed also asks for the font
  const auto lines = queue();
  EXPECT_EQ(lines.front().kind, 'T');

  const auto* hell = find(lines, "news-a1.epub");
  ASSERT_NE(hell, nullptr);
  EXPECT_EQ(hell->path, "/api/device/news/a1");
  EXPECT_EQ(hell->expect, 1200u);
  EXPECT_EQ(hell->caption, "BBC News");
  EXPECT_EQ(hell->logo, "logo-bbc-7.bmp");
  EXPECT_EQ(hell->before, "THREE WEEKS OF");
  EXPECT_EQ(hell->big, "HELL");
  EXPECT_EQ(hell->after, "");

  const auto* fall = find(lines, "news-a2.epub");
  ASSERT_NE(fall, nullptr);
  EXPECT_EQ(fall->big, "fall");  // the only 3-4 letter word ("Huang's" has 6 letters)
  EXPECT_EQ(tta::fetchTitle(*fall), "Nvidia shares fall further as Huang's affair delays financial filing");

  const auto* tamil = find(lines, "news-t1.epub");
  ASSERT_NE(tamil, nullptr);
  EXPECT_EQ(tamil->lang, "ta");
  EXPECT_EQ(tamil->big, "\xE0\xAE\x95\xE0\xAF\x87\xE0\xAE\xAE\xE0\xAE\xB0\xE0\xAE\xBE");  // syllables: 3 letters
  EXPECT_EQ(tamil->before, "\xE0\xAE\xAA\xE0\xAF\x81\xE0\xAE\xB2\xE0\xAE\xBF");

  const auto* lucid = find(lines, "news-x9.epub");
  ASSERT_NE(lucid, nullptr);
  EXPECT_EQ(lucid->big, "Lucid");  // digits and "-" never win
  EXPECT_EQ(lucid->logo, "");

  const auto* logo = find(lines, "logo-bbc-7.bmp");
  ASSERT_NE(logo, nullptr);
  EXPECT_EQ(logo->path, "/api/device/news/logo/bbc?v=7");
  EXPECT_TRUE(logo->bmp);
  EXPECT_EQ(logo->maxBytes, 4096u);
  EXPECT_FALSE(logo->hasCard());
  EXPECT_NE(find(lines, "logo-bbc-tamil-3.bmp"), nullptr);
  int prunes = 0;
  for (const auto& line : lines) prunes += line.kind == 'P';
  EXPECT_EQ(prunes, 2);
  EXPECT_NE(find(lines, "news-"), nullptr);
  EXPECT_NE(find(lines, "logo-"), nullptr);
}

TEST(TtaNewsApp, StageOneStopsWithoutAFreshList) {
  reset();
  NewsApp app;
  gIn["feed.tsv"] = feed();
  gOut["_fetched.tsv"] = "feed.tsv\terror\n";
  EXPECT_EQ(app.fetch(1, tta::kFetchComplete), 0);
  ASSERT_EQ(gLog.size(), 1u);
  EXPECT_EQ(gLog[0], "news: no new list");
  gOut["_fetched.tsv"] = "feed.tsv\tok\n";
  EXPECT_EQ(app.fetch(1, tta::kFetchLowMemory), 0);
}

TEST(TtaNewsApp, CapsSixtyArticlesFairlyAcrossSources) {
  reset();
  NewsApp app;
  std::string text;
  for (int i = 0; i < 50; ++i)
    text += "a" + std::to_string(i) + "\tBig\tTop\t10\tStory number " + std::to_string(i) + "\n";
  for (int i = 0; i < 20; ++i) text += "b" + std::to_string(i) + "\tSmall\tTop\t10\tOther story\n";
  gIn["feed.tsv"] = text;
  gOut["_fetched.tsv"] = "feed.tsv\tok\n";
  EXPECT_EQ(app.fetch(1, tta::kFetchComplete), tta::kFetchRun);
  const auto lines = queue();
  int articles = 0;
  for (const auto& line : lines) articles += line.kind == 'G';
  EXPECT_EQ(articles, 60);
  EXPECT_NE(find(lines, "news-b19.epub"), nullptr);  // every small-source story stays
  EXPECT_NE(find(lines, "news-a39.epub"), nullptr);
  EXPECT_EQ(find(lines, "news-a40.epub"), nullptr);  // the big source gives way, newest first
}

TEST(TtaNewsApp, StageTwoWritesTheIndexOfArticlesOnTheCardAndTheLogoLines) {
  reset();
  NewsApp app;
  gIn["feed.tsv"] = feed();
  gIn["news-a1.epub"] = "x";
  gIn["news-a2.epub"] = "x";
  gIn["news-x9.epub"] = "x";  // t1 failed to download: not listed
  gOut["_fetched.tsv"] =
      "news-a1.epub\tok\nnews-a2.epub\tskip\nnews-t1.epub\terror\nlogo-bbc-7.bmp\tok\nlogo-bbc-tamil-3.bmp\terror\n";
  EXPECT_EQ(app.fetch(2, tta::kFetchComplete), 0);
  EXPECT_EQ(gOut["_index.tsv"],
            "news-a1.epub\tBBC News\tWorld\tTHREE WEEKS OF HELL\ten\n"
            "news-a2.epub\tBBC News\tTop\tNvidia shares fall further as Huang's affair delays financial filing\ten\n"
            "news-x9.epub\tNews\tTech\t2027 - Lucid Gravity\n");
  EXPECT_EQ(gStore["ix"], 1);
  EXPECT_EQ(gBadge, 3);  // the tile badge counts the new articles at sync time (none read yet)
  ASSERT_EQ(gLog.size(), 2u);
  EXPECT_EQ(gLog[0], "logo error bbc-tamil");
  EXPECT_EQ(gLog[1], "logos want=2 got=1");

  gLog.clear();
  EXPECT_EQ(app.fetch(2, tta::kFetchLowMemory), 0);  // stopped early: the index still updates, no logo lines
  EXPECT_TRUE(gLog.empty());
  EXPECT_FALSE(gOut["_index.tsv"].empty());
}

TEST(TtaNewsApp, StageOneAsksForTamilWhenTheFreshFeedHasItEvenWithoutAList) {
  reset();
  NewsApp app;
  gIn["feed.tsv"] = feed();  // the first run: no list on the device yet
  gOut["_fetched.tsv"] = "feed.tsv\tok\n";
  const int32_t next = app.fetch(1, tta::kFetchComplete);
  EXPECT_NE(next & tta::kFetchRun, 0);
  EXPECT_EQ(tta::fetchScript(next), tta::kFetchScriptTamil);

  reset();
  NewsApp latin;
  gIn["feed.tsv"] = feed();
  const size_t at = gIn["feed.tsv"].find(kTamilTitle);
  ASSERT_NE(at, std::string::npos);
  gIn["feed.tsv"].replace(at, kTamilTitle.size(), "A plain English title");
  gIn["feed.tsv"].replace(gIn["feed.tsv"].find("\tta"), 3, "\ten");
  gOut["_fetched.tsv"] = "feed.tsv\tok\n";
  EXPECT_EQ(tta::fetchScript(latin.fetch(1, tta::kFetchComplete)), 0);
}

TEST(TtaNewsApp, OpeningWithNoStoredMarkersRebuildsAndOpensTheOutIndex) {
  reset();
  gViewIndex.clear();
  NewsApp app;
  gIn["feed.tsv"] = feed();
  gIn["news-a1.epub"] = "x";
  gOut["_fetched.tsv"] = "news-a1.epub\tok\n";
  app.init();  // no ix, no ixf, no list file: the store may have been lost
  EXPECT_NE(gOut["_index.tsv"].find("news-a1.epub\tBBC News\tWorld\tTHREE WEEKS OF HELL"), std::string::npos);
  EXPECT_EQ(gStore["ixf"], static_cast<int32_t>(gIn["feed.tsv"].size()));
  EXPECT_EQ(gViewIndex, "_index.tsv");
}

TEST(TtaNewsApp, OpeningRebuildsAnEmptyListFileEvenWhenTheMarkerMatches) {
  reset();
  gViewIndex.clear();
  NewsApp app;
  gIn["feed.tsv"] = feed();
  gIn["news-a1.epub"] = "x";
  gStore["ix"] = 1;
  gStore["ixf"] = static_cast<int32_t>(gIn["feed.tsv"].size());
  gOut["_index.tsv"] = "";
  app.init();
  EXPECT_NE(gOut["_index.tsv"].find("news-a1.epub\tBBC News\tWorld\tTHREE WEEKS OF HELL"), std::string::npos);
  EXPECT_EQ(gViewIndex, "_index.tsv");

  gLog.clear();
  app.init();  // list present and current: left alone
  EXPECT_TRUE(gLog.empty());
}

TEST(TtaNewsApp, OpeningRebuildsAStaleListWhenStageTwoCouldNotRun) {
  reset();
  gViewIndex.clear();
  NewsApp app;
  gIn["feed.tsv"] = feed();
  gIn["news-a1.epub"] = "x";
  gOut["_fetched.tsv"] = "feed.tsv\tok\n";
  EXPECT_NE(app.fetch(1, tta::kFetchComplete), 0);  // the queue is written; stage 2 never ran (no heap)
  EXPECT_EQ(gStore["ixf"], -1);
  EXPECT_TRUE(gOut["_index.tsv"].empty());
  gOut["_fetched.tsv"] = "news-a1.epub\tok\nlogo-bbc-7.bmp\tok\nlogo-bbc-tamil-3.bmp\tok\n";
  gLog.clear();
  app.init();  // the next open, on a fresh heap
  EXPECT_NE(gOut["_index.tsv"].find("news-a1.epub\tBBC News\tWorld\tTHREE WEEKS OF HELL"), std::string::npos);
  EXPECT_EQ(gStore["ix"], 1);
  EXPECT_EQ(gStore["ixf"], static_cast<int32_t>(gIn["feed.tsv"].size()));
  ASSERT_FALSE(gLog.empty());
  EXPECT_EQ(gLog.back(), "logos want=2 got=2");
  EXPECT_EQ(gViewIndex, "_index.tsv");

  gOut["_index.tsv"] = "kept";  // list and feed agree: opening leaves the list alone
  gLog.clear();
  app.init();
  EXPECT_EQ(gOut["_index.tsv"], "kept");
  EXPECT_TRUE(gLog.empty());
}

TEST(TtaFetchPlan, ParsesQueueLines) {
  tta::FetchLine line;
  ASSERT_TRUE(tta::parseFetchLine(
      "G\t/api/device/news/a1\tnews-a1.epub\t1200\t0\t-\tBBC\tlogo-b-1.bmp\ten\tA\tBIG\tC\r", line));
  EXPECT_EQ(line.kind, 'G');
  EXPECT_EQ(line.maxBytes, tta::kMaxFetchFileBytes);
  EXPECT_FALSE(line.always);
  EXPECT_TRUE(line.hasCard());
  EXPECT_EQ(line.after, "C");
  EXPECT_EQ(tta::fetchTitle(line), "A BIG C");
  ASSERT_TRUE(tta::parseFetchLine("G\t/api/x?v=1\tlogo.bmp\t0\t4096\tab", line));
  EXPECT_TRUE(line.always && line.bmp);
  EXPECT_EQ(line.maxBytes, 4096u);
  EXPECT_FALSE(line.hasCard());
  ASSERT_TRUE(tta::parseFetchLine("G\t/api/x\tbig.bin\t0\t99999999\t-", line));
  EXPECT_EQ(line.maxBytes, tta::kMaxFetchFileBytes);  // never above the engine cap
  ASSERT_TRUE(tta::parseFetchLine("P\tnews-", line));
  EXPECT_EQ(line.kind, 'P');
  ASSERT_TRUE(tta::parseFetchLine("T\tNewspaper", line));
  EXPECT_EQ(line.kind, 'T');

  EXPECT_FALSE(tta::parseFetchLine("G\thttps://evil.example/x\ta.bin\t0\t0\t-", line));  // portal paths only
  EXPECT_FALSE(tta::parseFetchLine("G\t/api/../x\ta.bin\t0\t0\t-", line));
  EXPECT_FALSE(tta::parseFetchLine("G\t/api//x\ta.bin\t0\t0\t-", line));
  EXPECT_FALSE(tta::parseFetchLine("G\t/api/x y\ta.bin\t0\t0\t-", line));
  EXPECT_FALSE(tta::parseFetchLine("G\t/api/x\t../a.bin\t0\t0\t-", line));
  EXPECT_FALSE(tta::parseFetchLine("G\t/api/x\ta.bin\tx\t0\t-", line));
  EXPECT_FALSE(tta::parseFetchLine("G\t/api/x\ta.bin\t0\t0\t-\tc\t../l.bmp\t\t\t\t", line));
  EXPECT_FALSE(tta::parseFetchLine("P\t../", line));
  EXPECT_FALSE(tta::parseFetchLine("T\t", line));
  EXPECT_FALSE(tta::parseFetchLine("# comment", line));
}

TEST(TtaFetchPlan, PrunesOnlyPrefixedFilesTheQueueDidNotName) {
  const std::vector<std::string> prefixes = {"news-", "logo-"};
  const std::vector<std::string> keep = {"news-a.epub", "logo-b-2.bmp"};
  EXPECT_FALSE(tta::fetchPrunes("news-a.epub", prefixes, keep));
  EXPECT_TRUE(tta::fetchPrunes("news-old.epub", prefixes, keep));
  EXPECT_TRUE(tta::fetchPrunes("news-index.tsv", prefixes, keep));  // the 1.x list goes too
  EXPECT_TRUE(tta::fetchPrunes("logo-b-1.bmp", prefixes, keep));    // an old logo version
  EXPECT_FALSE(tta::fetchPrunes("feed.tsv", prefixes, keep));
  EXPECT_FALSE(tta::fetchPrunes("habits.tsv", {}, keep));
  EXPECT_TRUE(tta::isLocalOutName("_fetch.tsv"));
  EXPECT_FALSE(tta::isLocalOutName("read.txt"));
}

// News 2.2.0: Newspapers home (one row per newspaper with its unread count), reading only, shared buttons.
TEST(TtaNewsApp, NewspapersHomeShowsUnreadCountsAndOpensOneNewspaper) {
  reset();
  NewsApp app;
  gOut["_index.tsv"] =
      "news-a1.epub\tBBC News\tWorld\tOne\ten\n"
      "news-a2.epub\tBBC News\tWorld\tTwo\ten\n"
      "news-t1.epub\tBBC Tamil\tTop\tThree\tta\n"
      "news-t2.epub\tBBC Tamil\tTop\tFour\tta\n";
  gOut["read.txt"] = "news-a1.epub\nnews-t1.epub\nnews-t2.epub\n";
  gStore["ixf"] = -1;
  app.init();  // no stored mode: Newspapers home
  app.call("tta_on_draw");
  ASSERT_EQ(gRows.size(), 3u);  // two newspapers + the "Sync now" row at the bottom (0.19.6)
  EXPECT_EQ(gRows[0], "BBC News");
  EXPECT_EQ(gRowCounts[0], 1);  // a2 unread
  EXPECT_EQ(gRows[1], "BBC Tamil");
  EXPECT_EQ(gRowCounts[1], 0);
  EXPECT_EQ(gBadge, 1);
  EXPECT_EQ(gHeader, "News");
  EXPECT_EQ(gHints, "Back\nOpen\nUp\nDown");
  EXPECT_EQ(gStore["m"], 0);
  EXPECT_EQ(gOut.count("_widget.txt"), 0u);  // only exit and fetch write the widget

  gFocus = 1;
  app.button(1, 1);  // long Confirm on home: no fetch, just open
  EXPECT_EQ(gStore["m"], 1);
  EXPECT_EQ(gHeader, "Newspaper");
  EXPECT_EQ(gHints, "Back\nOpen\nPrev\nNext");

  gNavs.clear();
  app.button(3);     // Right: next page
  app.button(2);     // Left: previous page
  app.button(5, 1);  // long Down: a page
  ASSERT_EQ(gNavs.size(), 3u);
  EXPECT_EQ(gNavs[0], std::make_pair(1, 1));
  EXPECT_EQ(gNavs[1], std::make_pair(1, -1));
  EXPECT_EQ(gNavs[2], std::make_pair(1, 1));
  EXPECT_EQ(gStore["m"], 1);  // Left stays in the newspaper
  app.button(1);              // Confirm: open the article
  EXPECT_EQ(gDocs, 1);
  app.button(1, 1);  // long Confirm: no Deliver Now in the app
  EXPECT_EQ(gRefresh, 0);

  app.button(6);  // Back: up to Newspapers
  EXPECT_EQ(gStore["m"], 0);
  EXPECT_EQ(gHeader, "News");
  EXPECT_EQ(gExit, 0);
  app.button(6);  // Back on home: leave the app
  EXPECT_EQ(gExit, 1);

  app.call("tta_on_exit");                                          // the Home widget: the one unread article
  EXPECT_EQ(gOut["_widget.txt"], "news-a2.epub\tBBC News\tTwo\n");  // file, source, title
  gOut["_open.txt"] = "news-a2.epub\t40\n";                         // the reader closed it part-read
  app.call("tta_on_exit");
  EXPECT_EQ(gOut["_widget.txt"], "news-a2.epub\tBBC News\tTwo\t40\n");  // continue, with its progress
  gOut["read.txt"] += "news-a2.epub\n";
  app.call("tta_on_exit");
  const std::string widget = gOut["_widget.txt"];
  EXPECT_EQ(widget.rfind("news-", 0), 0u) << widget;  // all read: a random article, no progress
  EXPECT_EQ(std::count(widget.begin(), widget.end(), '\t'), 2) << widget;
}

TEST(TtaNewsApp, NewspapersHomeWithoutNews) {
  reset();
  NewsApp app;
  app.init();
  app.call("tta_on_draw");
  ASSERT_EQ(gRows.size(), 2u);  // the empty text + "Sync now"
  EXPECT_EQ(gRows[0], "# No news yet.");
  EXPECT_EQ(gRows[1], "Sync now");
  gFocus = 0;
  app.button(1);
  EXPECT_EQ(gRefresh, 0);
  EXPECT_EQ(gStore["m"], 0);
}

// News 2.1.0 (fix B): articles and logos already on the card skip with their on-card size and no card.
TEST(TtaNewsApp, StageOneSkipsArticlesAndLogosAlreadyOnTheCardWithoutACard) {
  reset();
  NewsApp app;
  gIn["feed.tsv"] = feed();
  gIn["news-a1.epub"] = std::string(1234, 'x');
  gIn["logo-bbc-7.bmp"] = std::string(300, 'b');
  gOut["_fetched.tsv"] = "feed.tsv\tok\n";
  EXPECT_EQ(app.fetch(1, tta::kFetchComplete) & tta::kFetchRun, tta::kFetchRun);
  const auto lines = queue();
  const auto* old = find(lines, "news-a1.epub");
  ASSERT_NE(old, nullptr);  // still named, so the prune keeps it
  EXPECT_EQ(old->expect, 1234u);
  EXPECT_FALSE(old->hasCard());
  const auto* fresh = find(lines, "news-a2.epub");
  ASSERT_NE(fresh, nullptr);
  EXPECT_EQ(fresh->expect, 900u);
  EXPECT_TRUE(fresh->hasCard());
  const auto* logo = find(lines, "logo-bbc-7.bmp");
  ASSERT_NE(logo, nullptr);
  EXPECT_EQ(logo->expect, 300u);
  EXPECT_TRUE(logo->bmp);
  const auto* logoNew = find(lines, "logo-bbc-tamil-3.bmp");
  ASSERT_NE(logoNew, nullptr);
  EXPECT_EQ(logoNew->expect, 0u);
}
