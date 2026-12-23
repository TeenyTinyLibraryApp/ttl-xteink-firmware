#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "TtaFixtures.h"
#include "tta/TtaDisplayList.h"
#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"
#include "tta/TtaVm.h"

namespace {

// Test host: same import names as the X4 host (src/tta/TtaHost.cpp), backed by a map.
struct TestHost {
  tta::DisplayList list;
  std::map<std::string, int32_t> values;
  std::vector<std::string> logs;
};

TestHost& host(const tta::HostCall& call) { return *static_cast<TestHost*>(call.user); }

int32_t record(tta::HostCall& call, tta::DrawOp op, int32_t y, int32_t ptr, int32_t len) {
  const char* text = call.span(ptr, len);
  return text && host(call).list.add(op, 0, y, text, static_cast<size_t>(len)) ? 0 : -1;
}

const tta::HostImport kImports[] = {
    {"ui_clear", "i()", 0,
     [](tta::HostCall& c, const int32_t*) {
       host(c).list.clear();
       return 0;
     },
     0},
    {"ui_header", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::Header, 0, a[0], a[1]); }, 0},
    {"ui_bigtext", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::BigText, a[0], a[1], a[2]); }, 0},
    {"ui_hints", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::Hints, 0, a[0], a[1]); }, 0},
    {"ui_size", "i(i)", 1, [](tta::HostCall&, const int32_t* a) { return a[0] ? 800 : 480; }, 0},
    {"store_get", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       const char* key = c.span(a[0], a[1]);
       if (!key) return 0;
       const auto it = host(c).values.find(std::string(key, a[1]));
       return it == host(c).values.end() ? a[2] : it->second;
     },
     0},
    {"store_set", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       const char* key = c.span(a[0], a[1]);
       if (!key) return -1;
       host(c).values[std::string(key, a[1])] = a[2];
       return 0;
     },
     0},
    {"log", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       const char* text = c.span(a[0], a[1]);
       if (!text) return -1;
       host(c).logs.emplace_back(text, a[1]);
       return 0;
     },
     0},
    // Gated rows (permission in.read), standing in for the SD-backed X4 rows.
    {"in_size", "i(ii)", 2, [](tta::HostCall& c, const int32_t* a) { return c.span(a[0], a[1]) ? 123 : -1; },
     tta::kPermInRead},
    {"in_read", "i(iiiii)", 5,
     [](tta::HostCall& c, const int32_t* a) {
       uint8_t* buf = c.bytes(a[3], a[4]);
       if (!c.span(a[0], a[1]) || !buf) return -1;
       std::memcpy(buf, "abcd", 4);
       return a[2] + a[4];  // offset + size: proves all five arguments arrive
     },
     tta::kPermInRead},
};

std::unique_ptr<uint8_t[]> copyOf(const uint8_t* data, size_t size) {
  auto out = std::make_unique<uint8_t[]>(size);
  std::memcpy(out.get(), data, size);
  return out;
}

constexpr tta::VmLimits kLimits{16 * 1024, 2 * 1024};

constexpr uint8_t kAllPermissions = 0xff;

bool loadFixture(tta::Vm& vm, TestHost& testHost, const uint8_t* data, size_t size,
                 const tta::VmLimits& limits = kLimits, uint8_t granted = kAllPermissions) {
  return vm.load(copyOf(data, size), static_cast<uint32_t>(size), limits, kImports, std::size(kImports), granted,
                 &testHost);
}

// Fake clock for the watchdog: every read moves time on by 50 ms.
uint32_t gFakeNow = 0;
uint32_t fakeClock() { return gFakeNow += 50; }

std::string bigText(const TestHost& h) {
  for (size_t i = 0; i < h.list.size(); ++i) {
    if (h.list[i].op == tta::DrawOp::BigText) return std::string(h.list.text(h.list[i]));
  }
  return {};
}

}  // namespace

TEST(TtaVm, ClickCountsDrawsAndStores) {
  TestHost h;
  h.values["click"] = 41;
  tta::Vm vm;
  ASSERT_TRUE(loadFixture(vm, h, kClickWasm, sizeof(kClickWasm))) << vm.error();
  EXPECT_EQ(vm.memorySize(), 16u * 1024);
  ASSERT_TRUE(vm.call(tta::Export::Init));
  ASSERT_TRUE(vm.call(tta::Export::Draw));
  EXPECT_EQ(bigText(h), "41");
  ASSERT_EQ(h.list.size(), 3u);
  EXPECT_EQ(h.list.text(h.list[0]), "Click");
  EXPECT_EQ(h.list[1].y, 800 / 2 + 50);
  EXPECT_EQ(h.list.text(h.list[2]), "Back\n+1\nClear\n");

  ASSERT_TRUE(vm.call(tta::Export::Button, 1, 0));  // Confirm
  ASSERT_TRUE(vm.call(tta::Export::Draw));
  EXPECT_EQ(bigText(h), "42");
  EXPECT_EQ(h.values["click"], 42);
  ASSERT_TRUE(vm.call(tta::Export::Button, 1, 1));  // long Confirm clears
  ASSERT_TRUE(vm.call(tta::Export::Draw));
  EXPECT_EQ(bigText(h), "0");
  EXPECT_TRUE(vm.call(tta::Export::Exit));  // optional export, not in Click
}

TEST(TtaVm, ClickSanitizesAStoredValueAboveTheCap) {
  TestHost h;
  h.values["click"] = 100000;
  tta::Vm vm;
  ASSERT_TRUE(loadFixture(vm, h, kClickWasm, sizeof(kClickWasm)));
  ASSERT_TRUE(vm.call(tta::Export::Init));
  ASSERT_TRUE(vm.call(tta::Export::Draw));
  EXPECT_EQ(bigText(h), "0");
}

TEST(TtaVm, MemoryClampBacksOnlyTheManifestBytes) {
  TestHost h;
  tta::Vm vm;
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm)));
  const int32_t inside[] = {16 * 1024 - 4, 7};
  int32_t result = 0;
  ASSERT_TRUE(vm.call("poke", inside, 2, &result)) << vm.error();
  EXPECT_EQ(result, 7);
  const int32_t outside[] = {20000, 1};  // inside the 64 KB wasm page, outside the 16 KB backing
  EXPECT_FALSE(vm.call("poke", outside, 2, &result));
  EXPECT_NE(vm.error(), nullptr);
  EXPECT_FALSE(vm.loaded());  // a trap stops the app
}

TEST(TtaVm, HostImportsReadAppMemory) {
  TestHost h;
  tta::Vm vm;
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm)));
  int32_t result = -1;
  ASSERT_TRUE(vm.call("say", nullptr, 0, &result));
  EXPECT_EQ(result, 0);
  ASSERT_EQ(h.logs.size(), 1u);
  EXPECT_EQ(h.logs[0], "hi");
  const int32_t loops[] = {100};
  ASSERT_TRUE(vm.call("spin", loops, 1, &result));
  EXPECT_EQ(result, 4950);
}

TEST(TtaVm, TrapStopsTheAppAndTheVmCanLoadAgain) {
  TestHost h;
  tta::Vm vm;
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm)));
  EXPECT_FALSE(vm.call("boom", nullptr, 0));
  EXPECT_NE(vm.error(), nullptr);
  ASSERT_TRUE(loadFixture(vm, h, kClickWasm, sizeof(kClickWasm)));
  EXPECT_EQ(vm.error(), nullptr);
}

TEST(TtaVm, BadModulesAreRejected) {
  TestHost h;
  tta::Vm vm;
  EXPECT_FALSE(loadFixture(vm, h, kClickWasm, sizeof(kClickWasm) / 2));
  EXPECT_NE(vm.error(), nullptr);
  const uint8_t junk[] = {0x00, 0x61, 0x73, 0x6d, 0x02, 0x00, 0x00, 0x00};
  EXPECT_FALSE(loadFixture(vm, h, junk, sizeof(junk)));
  EXPECT_FALSE(vm.call(tta::Export::Init));  // nothing loaded
}

TEST(TtaVm, MissingExportOrWrongArityIsHandled) {
  TestHost h;
  tta::Vm vm;
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm)));
  EXPECT_TRUE(vm.call(tta::Export::Draw));  // probe has no tta_on_draw
  EXPECT_FALSE(vm.call("nope", nullptr, 0));
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm)));
  EXPECT_FALSE(vm.call("poke", nullptr, 0));
}

TEST(TtaDisplayList, DropsWhatDoesNotFit) {
  tta::DisplayList list;
  const std::string big(tta::DisplayList::kTextBytes, 'x');
  EXPECT_TRUE(list.add(tta::DrawOp::Text, 1, 2, big.data(), big.size()));
  EXPECT_FALSE(list.add(tta::DrawOp::Text, 1, 2, "y", 1));
  list.clear();
  for (size_t i = 0; i < tta::DisplayList::kMaxItems; ++i) EXPECT_TRUE(list.add(tta::DrawOp::Text, 0, 0, "a", 1));
  EXPECT_FALSE(list.add(tta::DrawOp::Text, 0, 0, "a", 1));
  EXPECT_TRUE(list.add(tta::DrawOp::Header, 0, 0, nullptr, 0) == false);
  list.clear();
  ASSERT_TRUE(list.add(tta::DrawOp::Text, 70000, -70000, "z", 1));
  EXPECT_EQ(list[0].x, 32767);
  EXPECT_EQ(list[0].y, -32768);
}

TEST(TtaLimits, AppIdsAndFileNames) {
  EXPECT_TRUE(tta::isSafeAppId("click"));
  EXPECT_TRUE(tta::isSafeAppId("news-2"));
  EXPECT_FALSE(tta::isSafeAppId(""));
  EXPECT_FALSE(tta::isSafeAppId("Click"));
  EXPECT_FALSE(tta::isSafeAppId("../x"));
  EXPECT_FALSE(tta::isSafeAppId(std::string(25, 'a')));
  EXPECT_TRUE(tta::isSafeFileName("app.wasm"));
  EXPECT_FALSE(tta::isSafeFileName(".."));
  EXPECT_FALSE(tta::isSafeFileName("a/b"));
  EXPECT_EQ(tta::appPath("click", "System", "app.json"), "/TTL/System/Apps/click/System/app.json");
  EXPECT_EQ(tta::appPath("click", "Out"), "/TTL/System/Apps/click/Out");
}

TEST(TtaManifest, ParsesAndClamps) {
  tta::Manifest m;
  ASSERT_TRUE(tta::parseManifest(
      R"({"schema":1,"id":"click","name":"Click","version":"1.0.0","memory":{"linear":16384,"stack":2048}})", m));
  EXPECT_EQ(m.id, "click");
  EXPECT_EQ(m.entry, "app.wasm");
  EXPECT_EQ(m.limits.linearBytes, 16384u);
  EXPECT_EQ(m.limits.stackBytes, 2048u);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"s","memory":{"stack":8192}})", m));
  EXPECT_EQ(m.limits.stackBytes, 3u * 1024);  // 3 KB stack per call
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"big","memory":{"linear":1048576,"stack":1}})", m));
  EXPECT_EQ(m.name, "big");
  EXPECT_EQ(m.limits.linearBytes, tta::kMaxLinearBytes);
  EXPECT_EQ(m.limits.stackBytes, tta::kMinStackBytes);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"d"})", m));
  EXPECT_EQ(m.limits.linearBytes, tta::kDefaultLinearBytes);
  EXPECT_FALSE(tta::parseManifest(R"({"schema":2,"id":"click"})", m));
  EXPECT_FALSE(tta::parseManifest(R"({"schema":1,"id":"../etc"})", m));
  EXPECT_FALSE(tta::parseManifest(R"({"schema":1,"id":"click","entry":"../x.wasm"})", m));
  EXPECT_FALSE(tta::parseManifest("not json", m));
}

TEST(TtaManifest, ReadsFeedAppFlag) {
  tta::Manifest m;
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"magazine","feedApp":true})", m));
  EXPECT_TRUE(m.feedApp);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"news"})", m));
  EXPECT_FALSE(m.feedApp);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"lab","feedApp":"yes"})", m));
  EXPECT_FALSE(m.feedApp);
}

TEST(TtaManifest, ReadsAllMvpFields) {
  tta::Manifest m;
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"click","name":"Click","version":"1.0.0","build":3,
      "summary":"Tap counter","icon":"Recent","abi":1,"minCore":1,"permissions":["ui","input","store","in.read","out.write"],
      "surfaces":{"page":true,"widget":false},"future":{"x":1}})",
                                 m));
  EXPECT_EQ(m.summary, "Tap counter");
  EXPECT_EQ(m.icon, "Recent");
  EXPECT_EQ(m.build, 3u);
  EXPECT_EQ(m.minCore, 1);
  EXPECT_EQ(m.permissions, tta::kPermUi | tta::kPermInput | tta::kPermStore | tta::kPermInRead | tta::kPermOutWrite);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"d","description":"From the catalog"})", m));
  EXPECT_EQ(m.summary, "From the catalog");
  EXPECT_EQ(m.permissions, 0);
  EXPECT_EQ(m.abi, 1);
}

TEST(TtaManifest, RejectsBadFields) {
  tta::Manifest m;
  const char* bad[] = {
      R"({"schema":1,"id":"a","permissions":["net"]})",                    // unknown permission
      R"({"schema":1,"id":"a","permissions":"ui"})",                       // not a list
      R"({"schema":1,"id":"a","permissions":[1]})",                        // not a name
      R"({"schema":1,"id":"a","surfaces":{"widget":{"refreshMin":30}}})",  // widget only
      R"({"schema":1,"id":"a","surfaces":{"page":true,"homeRow":true}})",  // backlog surface
      R"({"schema":1,"id":"a","surfaces":{"page":false}})",
      R"({"schema":1,"id":"a","surfaces":true})",
      R"({"schema":1,"id":"a","name":""})",
      R"({"schema":1,"id":"a","summary":"0123456789012345678901234567890123456789012345678"})",  // 49 chars
      R"({"schema":1,"id":"a","icon":"ThirteenChars"})",
      R"({"schema":1,"id":"a","build":-1})",
      R"({"schema":1,"id":"a","minCore":70000})",
      R"({"schema":1,"id":"a","abi":0})",
      R"({"schema":1,"id":"a","version":"1234567890123456"})",
      R"({"schema":1})",
      R"([1,2])",
  };
  for (const char* json : bad) EXPECT_FALSE(tta::parseManifest(json, m)) << json;
  EXPECT_FALSE(tta::parseManifest(std::string(tta::kMaxManifestBytes + 1, ' '), m));
}

TEST(TtaManifest, StatusGatesCoreAndSize) {
  tta::Manifest m;
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"a","minCore":1})", m));
  EXPECT_EQ(tta::appStatus(m, 1000), tta::AppStatus::Ok);
  EXPECT_EQ(tta::appStatus(m, tta::kMaxAppBytes), tta::AppStatus::Ok);
  EXPECT_EQ(tta::appStatus(m, tta::kMaxAppBytes + 1), tta::AppStatus::TooBig);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"a","minCore":9})", m));
  EXPECT_EQ(tta::appStatus(m, 1000), tta::AppStatus::NeedsUpdate);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"a","abi":2,"minCore":4})", m));  // News 1.3.0 still runs
  EXPECT_EQ(tta::appStatus(m, 1000), tta::AppStatus::Ok);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"a","abi":3,"minCore":5,"permissions":["stats","clock"]})",
                                 m));  // v3 (this build)
  EXPECT_EQ(m.permissions, tta::kPermStats | tta::kPermClock);
  EXPECT_EQ(tta::appStatus(m, 1000), tta::AppStatus::Ok);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"a","abi":5})", m));
  EXPECT_EQ(tta::appStatus(m, 1000), tta::AppStatus::NeedsUpdate);
}

TEST(TtaLimits, PathsAndOutQuota) {
  EXPECT_EQ(tta::pendingPath("click"), "/TTL/System/Apps/.pending/click");
  EXPECT_FALSE(tta::isSafeAppId(".pending"));  // never listed as an app
  EXPECT_TRUE(tta::outWriteFits(tta::kMaxOutFileBytes, false, tta::kMaxOutFiles - 1));
  EXPECT_FALSE(tta::outWriteFits(tta::kMaxOutFileBytes + 1, true, 0));
  EXPECT_FALSE(tta::outWriteFits(1, false, tta::kMaxOutFiles));  // a new file over the count
  EXPECT_TRUE(tta::outWriteFits(1, true, tta::kMaxOutFiles));    // rewriting an existing one is fine
}

TEST(TtaVm, UngrantedImportsTrap) {
  TestHost h;
  tta::Vm vm;
  int32_t result = 0;
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm), kLimits, tta::kPermUi)) << vm.error();
  ASSERT_TRUE(vm.call("say", nullptr, 0, &result));  // log needs no permission
  EXPECT_FALSE(vm.call("insize", nullptr, 0, &result));
  EXPECT_FALSE(vm.loaded());
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm), kLimits, tta::kPermInRead));
  ASSERT_TRUE(vm.call("insize", nullptr, 0, &result)) << vm.error();
  EXPECT_EQ(result, 123);
}

TEST(TtaVm, FiveArgumentImport) {
  TestHost h;
  tta::Vm vm;
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm)));
  const int32_t offset[] = {10};
  int32_t result = 0;
  ASSERT_TRUE(vm.call("inread", offset, 1, &result)) << vm.error();
  EXPECT_EQ(result, 14);
}

TEST(TtaVm, WatchdogStopsAnEndlessLoop) {
  TestHost h;
  tta::Vm vm;
  tta::Vm::setClock(fakeClock);
  tta::VmLimits limits = kLimits;
  limits.callBudgetMs = tta::kCallBudgetMs;
  ASSERT_TRUE(loadFixture(vm, h, kProbeWasm, sizeof(kProbeWasm), limits));
  const int32_t loops[] = {100};
  int32_t result = 0;
  ASSERT_TRUE(vm.call("spin", loops, 1, &result));  // short work is untouched
  EXPECT_EQ(result, 4950);
  const int32_t forever[] = {1};
  EXPECT_FALSE(vm.call("hang", forever, 1, &result));
  ASSERT_NE(vm.error(), nullptr);
  EXPECT_STREQ(vm.error(), "app took too long");
  EXPECT_FALSE(vm.loaded());
  ASSERT_TRUE(loadFixture(vm, h, kClickWasm, sizeof(kClickWasm), limits));  // the OS carries on
  EXPECT_TRUE(vm.call(tta::Export::Init));
  tta::Vm::setClock(nullptr);
}
