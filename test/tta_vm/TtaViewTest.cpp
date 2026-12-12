#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "TtaFixtures.h"
#include "tta/TtaDocs.h"
#include "tta/TtaHost.h"
#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"
#include "tta/TtaView.h"
#include "tta/TtaVm.h"
#include "ttl/TtlSyncCore.h"

namespace {

// Records what the app asked for; answers queries from a settable cursor.
struct FakeView final : tta::ListView {
  std::string index;
  int32_t openSource = -1;
  int32_t openRow = -1;
  std::vector<std::pair<int, int>> navs;
  int docs = 0;
  int32_t source = 0;
  int32_t row = 0;
  int32_t articles = 9;

  void openList(std::string_view name, int32_t s, int32_t r) override {
    index.assign(name);
    openSource = s;
    openRow = r;
  }
  void navigate(tta::ViewNav kind, int32_t direction) override {
    navs.emplace_back(kind, direction);
    row += direction;  // a stand-in cursor move
  }
  int32_t query(tta::ViewQuery which) const override {
    switch (which) {
      case tta::kViewSource:
        return source;
      case tta::kViewRow:
        return row;
      case tta::kViewArticles:
        return articles;
      default:
        return 3;
    }
  }
  void openDocument() override { ++docs; }
  bool refreshFeed() override {
    ++refreshes;
    return true;
  }
  int refreshes = 0;
};

std::map<std::string, int32_t> gStore;
int32_t gReadSize = -1;  // what out_size("read.txt") answers; -1 = no file

tta::HostState& stateOf(const tta::HostCall& call) { return *static_cast<tta::HostState*>(call.user); }

int32_t record(tta::HostCall& call, tta::DrawOp op, int32_t ptr, int32_t len) {
  const char* text = call.span(ptr, len);
  return text && stateOf(call).list.add(op, 0, 0, text, static_cast<size_t>(len)) ? 0 : -1;
}

const tta::HostImport kImports[] = {
    {"ui_clear", "i()", 0,
     [](tta::HostCall& c, const int32_t*) {
       stateOf(c).list.clear();
       return 0;
     },
     0},
    {"ui_header", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::Header, a[0], a[1]); }, 0},
    {"ui_hints", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::Hints, a[0], a[1]); }, 0},
    {"ui_text", "i(iiii)", 4,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::Text, a[2], a[3]); }, 0},
    {"ui_size", "i(i)", 1, [](tta::HostCall&, const int32_t* a) { return a[0] ? 800 : 480; }, 0},
    {"out_size", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       const char* name = c.span(a[0], a[1]);
       return name && std::string(name, static_cast<size_t>(a[1])) == "read.txt" ? gReadSize : -1;
     },
     0},
    {"store_get", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       const char* key = c.span(a[0], a[1]);
       if (!key) return -1;
       const auto it = gStore.find(std::string(key, static_cast<size_t>(a[1])));
       return it == gStore.end() ? a[2] : it->second;
     },
     0},
    {"store_set", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       const char* key = c.span(a[0], a[1]);
       if (!key) return -1;
       gStore[std::string(key, static_cast<size_t>(a[1]))] = a[2];
       return 0;
     },
     0},
    {"in_size", "i(ii)", 2, [](tta::HostCall&, const int32_t*) { return -1; }, 0},  // no feed.tsv
    // News 2.1.0 home rows (sdk/feedhome.h): no files here, so the rows are not inspected.
    {"out_read", "i(iiiii)", 5, [](tta::HostCall&, const int32_t*) { return -1; }, 0},
    {"rows_show", "i()", 0, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
    {"rows_clear", "i()", 0, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
    {"rows_add", "i(iiiii)", 5, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
    {"rows_get", "i(i)", 1, [](tta::HostCall&, const int32_t*) { return -1; }, 0},
    {"badge_set", "i(i)", 1, [](tta::HostCall&, const int32_t*) { return 0; }, 0},
    {"view_open", "i(iiii)", 4, tta::viewOpen, tta::kPermView},
    {"view_nav", "i(ii)", 2, tta::viewNav, tta::kPermView},
    {"view_get", "i(i)", 1, tta::viewGet, tta::kPermView},
    {"view_doc", "i()", 0, tta::viewDoc, tta::kPermView},
    {"view_show", "i()", 0, tta::viewShow, tta::kPermView},
    {"view_refresh", "i()", 0, tta::viewRefresh, tta::kPermView},
};

constexpr tta::VmLimits kLimits{16 * 1024, 2 * 1024};  // News 2.0.0 manifest

bool loadNewsView(tta::Vm& vm, tta::HostState& state, const uint8_t granted) {
  auto code = std::make_unique<uint8_t[]>(sizeof(kNewsWasm));
  std::memcpy(code.get(), kNewsWasm, sizeof(kNewsWasm));
  return vm.load(std::move(code), sizeof(kNewsWasm), kLimits, kImports, std::size(kImports), granted, &state);
}

constexpr uint8_t kAppPermissions =
    tta::kPermUi | tta::kPermInput | tta::kPermStore | tta::kPermView | tta::kPermOutWrite;

}  // namespace

TEST(TtaView, NewsViewAppDrivesTheFirmwareList) {
  gStore.clear();
  gStore["m"] = 1;  // News 2.1.0: the list of one newspaper
  gReadSize = -1;
  gStore["src"] = 2;
  gStore["row"] = 5;
  FakeView view;
  tta::HostState state;
  state.view = &view;
  tta::Vm vm;
  ASSERT_TRUE(loadNewsView(vm, state, kAppPermissions)) << vm.error();

  ASSERT_TRUE(vm.call(tta::Export::Init)) << vm.error();
  EXPECT_EQ(view.index, "_index.tsv");  // 2.0.3: the list is Out/_index.tsv only
  EXPECT_EQ(view.openSource, 2);        // the stored cursor is handed straight to the firmware
  EXPECT_EQ(view.openRow, 5);

  ASSERT_TRUE(vm.call(tta::Export::Draw));
  ASSERT_EQ(state.list.size(), 3u);
  EXPECT_EQ(state.list[0].op, tta::DrawOp::Header);
  EXPECT_EQ(state.list[1].op, tta::DrawOp::View);
  EXPECT_EQ(state.list[2].op, tta::DrawOp::Hints);

  ASSERT_TRUE(vm.call(tta::Export::Button, 3, 0));  // Right: next page
  ASSERT_TRUE(vm.call(tta::Export::Button, 2, 0));  // Left: previous page (News 2.2.0)
  ASSERT_TRUE(vm.call(tta::Export::Button, 5, 1));  // long Down: a page
  ASSERT_TRUE(vm.call(tta::Export::Button, 4, 0));  // Up: previous article
  const std::vector<std::pair<int, int>> expected = {
      {tta::kViewLongStep, 1}, {tta::kViewLongStep, -1}, {tta::kViewLongStep, 1}, {tta::kViewStep, -1}};
  EXPECT_EQ(view.navs, expected);
  EXPECT_EQ(gStore["row"], view.row);  // the cursor ints are saved after each move
  EXPECT_EQ(gStore["src"], view.source);

  ASSERT_TRUE(vm.call(tta::Export::Button, 1, 0));  // Confirm
  EXPECT_EQ(view.docs, 1);
  EXPECT_EQ(view.refreshes, 0);
  ASSERT_TRUE(vm.call(tta::Export::Button, 1, 1));  // long Confirm: no fetch in the app (News 2.2.0)
  EXPECT_EQ(view.refreshes, 0);
  EXPECT_EQ(view.docs, 2);
}

TEST(TtaView, NewsMovesOnOnlyAfterAnArticleWasFinished) {
  gStore.clear();
  gStore["m"] = 1;  // News 2.1.0: the list of one newspaper
  gReadSize = 0;
  FakeView view;
  tta::HostState state;
  state.view = &view;
  tta::Vm vm;
  ASSERT_TRUE(loadNewsView(vm, state, kAppPermissions)) << vm.error();
  ASSERT_TRUE(vm.call(tta::Export::Init));  // first run: no stored size, nothing to advance
  ASSERT_TRUE(vm.call(tta::Export::Draw));
  EXPECT_TRUE(view.navs.empty());
  EXPECT_EQ(gStore["rs"], 0);

  gReadSize = 12;  // the firmware marked an article read at its end, then restarted the app
  tta::Vm again;
  ASSERT_TRUE(loadNewsView(again, state, kAppPermissions));
  ASSERT_TRUE(again.call(tta::Export::Init));
  ASSERT_TRUE(again.call(tta::Export::Draw));
  ASSERT_TRUE(again.call(tta::Export::Draw));  // later frames do not move again
  ASSERT_EQ(view.navs.size(), 1u);
  EXPECT_EQ(view.navs[0], std::make_pair(static_cast<int>(tta::kViewNextUnread), 1));  // core 4
  EXPECT_EQ(gStore["row"], view.row);
  EXPECT_EQ(gStore["rs"], 12);

  tta::Vm back;  // left an article with Back: the list did not grow, the cursor stays
  ASSERT_TRUE(loadNewsView(back, state, kAppPermissions));
  ASSERT_TRUE(back.call(tta::Export::Init));
  ASSERT_TRUE(back.call(tta::Export::Draw));
  EXPECT_EQ(view.navs.size(), 1u);

  gReadSize = 4;  // the host pruned old entries: a shrink is not reading
  tta::Vm pruned;
  ASSERT_TRUE(loadNewsView(pruned, state, kAppPermissions));
  ASSERT_TRUE(pruned.call(tta::Export::Init));
  ASSERT_TRUE(pruned.call(tta::Export::Draw));
  EXPECT_EQ(view.navs.size(), 1u);
  EXPECT_EQ(gStore["rs"], 4);
}

TEST(TtaView, NewsExplainsAnEmptyList) {
  gStore.clear();
  FakeView view;
  view.articles = 0;
  tta::HostState state;
  state.view = &view;
  tta::Vm vm;
  ASSERT_TRUE(loadNewsView(vm, state, kAppPermissions)) << vm.error();
  ASSERT_TRUE(vm.call(tta::Export::Init));
  ASSERT_TRUE(vm.call(tta::Export::Draw));
  ASSERT_EQ(state.list.size(), 2u);  // News 2.1.0: Newspapers home (rows view), header and hints
  EXPECT_EQ(state.list[0].op, tta::DrawOp::Header);
  EXPECT_EQ(state.list[1].op, tta::DrawOp::Hints);
  ASSERT_TRUE(vm.call(tta::Export::Button, 1, 0));  // Confirm with no newspapers: nothing (fetch is One Sync's)
  EXPECT_EQ(view.refreshes, 0);
  EXPECT_EQ(view.docs, 0);
}

TEST(TtaView, ViewImportsNeedThePermission) {
  gStore.clear();
  FakeView view;
  tta::HostState state;
  state.view = &view;
  tta::Vm vm;
  ASSERT_TRUE(loadNewsView(vm, state, tta::kPermUi | tta::kPermInput | tta::kPermStore | tta::kPermOutWrite))
      << vm.error();
  EXPECT_FALSE(vm.call(tta::Export::Init));  // view_open is unlinked: the app stops
  EXPECT_TRUE(view.index.empty());
}

TEST(TtaView, BadArgumentsAreRejected) {
  FakeView view;
  tta::HostState state;
  state.view = &view;
  uint8_t memory[64] = "news-index.tsv../x";
  tta::HostCall call{&state, memory, sizeof(memory)};

  const int32_t good[] = {0, 14, 1, 2};
  EXPECT_EQ(tta::viewOpen(call, good), 0);
  const int32_t unsafe[] = {14, 4, 0, 0};  // "../x" is not a plain file name
  EXPECT_EQ(tta::viewOpen(call, unsafe), -1);
  const int32_t outside[] = {60, 40, 0, 0};
  EXPECT_EQ(tta::viewOpen(call, outside), -1);  // out of app memory
  EXPECT_TRUE(call.trap);

  const int32_t nextUnread[] = {tta::kViewNextUnread, 1};
  EXPECT_EQ(tta::viewNav(call, nextUnread), 0);
  EXPECT_EQ(view.navs.back().first, tta::kViewNextUnread);
  const int32_t badKind[] = {tta::kViewNavCount, 1};
  EXPECT_EQ(tta::viewNav(call, badKind), -1);
  const int32_t noDirection[] = {tta::kViewStep, 0};
  EXPECT_EQ(tta::viewNav(call, noDirection), -1);
  const int32_t farRight[] = {tta::kViewStep, 99};
  EXPECT_EQ(tta::viewNav(call, farRight), 0);
  EXPECT_EQ(view.navs.back().second, 1);  // any positive value means +1

  const int32_t badQuery[] = {tta::kViewQueryCount};
  EXPECT_EQ(tta::viewGet(call, badQuery), -1);
  const int32_t articles[] = {tta::kViewArticles};
  EXPECT_EQ(tta::viewGet(call, articles), 9);

  state.view = nullptr;  // the activity has no list: every call fails, nothing crashes
  EXPECT_EQ(tta::viewNav(call, farRight), -1);
  EXPECT_EQ(tta::viewDoc(call, nullptr), -1);
  EXPECT_EQ(tta::viewGet(call, articles), -1);
}

TEST(TtaView, ShowRecordsOneViewItemAndHonoursTheListCap) {
  tta::HostState state;
  tta::HostCall call{&state, nullptr, 0};
  EXPECT_EQ(tta::viewShow(call, nullptr), 0);
  ASSERT_EQ(state.list.size(), 1u);
  EXPECT_EQ(state.list[0].op, tta::DrawOp::View);
  for (size_t i = 1; i < tta::DisplayList::kMaxItems; ++i) EXPECT_EQ(tta::viewShow(call, nullptr), 0);
  EXPECT_EQ(tta::viewShow(call, nullptr), -1);  // full
}

TEST(TtaManifest, ViewPermissionAndAbi2) {
  tta::Manifest m;
  ASSERT_TRUE(tta::parseManifest(
      R"({"schema":1,"id":"news","abi":2,"minCore":2,"permissions":["ui","input","store","view","out.write"]})", m));
  EXPECT_EQ(m.permissions, kAppPermissions);
  EXPECT_EQ(tta::appStatus(m, 1000), tta::AppStatus::Ok);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"click","abi":1,"minCore":1,"permissions":["ui"]})", m));
  EXPECT_EQ(tta::appStatus(m, 1000), tta::AppStatus::Ok);  // Click (ABI 1) keeps running
  EXPECT_FALSE(tta::parseManifest(R"({"schema":1,"id":"a","permissions":["views"]})", m));
}

TEST(TtaLimits, DocumentPathsBelongToTheirApp) {
  const auto doc = tta::docOfInPath("/TTL/System/Apps/news/In/ta-01.epub");
  EXPECT_EQ(doc.appId, "news");
  EXPECT_EQ(doc.file, "ta-01.epub");
  EXPECT_TRUE(tta::docOfInPath("/TTL/System/Apps/news/Out/read.txt").appId.empty());
  EXPECT_TRUE(tta::docOfInPath("/TTL/System/Apps/news/In/").appId.empty());
  EXPECT_TRUE(tta::docOfInPath("/TTL/System/Apps/news/In/a/b.epub").appId.empty());
  EXPECT_TRUE(tta::docOfInPath("/TTL/System/Apps/.pending/In/x.epub").appId.empty());
  EXPECT_TRUE(tta::docOfInPath("/TTL/System/Apps/Bad_Id/In/x.epub").appId.empty());
  EXPECT_TRUE(tta::docOfInPath("/TTL/News/x.epub").appId.empty());
  EXPECT_TRUE(tta::docOfInPath("").appId.empty());
}
