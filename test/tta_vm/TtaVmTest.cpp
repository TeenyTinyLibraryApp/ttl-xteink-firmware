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
     }},
    {"ui_header", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::Header, 0, a[0], a[1]); }},
    {"ui_bigtext", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::BigText, a[0], a[1], a[2]); }},
    {"ui_hints", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) { return record(c, tta::DrawOp::Hints, 0, a[0], a[1]); }},
    {"ui_size", "i(i)", 1, [](tta::HostCall&, const int32_t* a) { return a[0] ? 800 : 480; }},
    {"store_get", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       const char* key = c.span(a[0], a[1]);
       if (!key) return 0;
       const auto it = host(c).values.find(std::string(key, a[1]));
       return it == host(c).values.end() ? a[2] : it->second;
     }},
    {"store_set", "i(iii)", 3,
     [](tta::HostCall& c, const int32_t* a) {
       const char* key = c.span(a[0], a[1]);
       if (!key) return -1;
       host(c).values[std::string(key, a[1])] = a[2];
       return 0;
     }},
    {"log", "i(ii)", 2,
     [](tta::HostCall& c, const int32_t* a) {
       const char* text = c.span(a[0], a[1]);
       if (!text) return -1;
       host(c).logs.emplace_back(text, a[1]);
       return 0;
     }},
};

std::unique_ptr<uint8_t[]> copyOf(const uint8_t* data, size_t size) {
  auto out = std::make_unique<uint8_t[]>(size);
  std::memcpy(out.get(), data, size);
  return out;
}

constexpr tta::VmLimits kLimits{16 * 1024, 2 * 1024};

bool loadFixture(tta::Vm& vm, TestHost& testHost, const uint8_t* data, size_t size,
                 const tta::VmLimits& limits = kLimits) {
  return vm.load(copyOf(data, size), static_cast<uint32_t>(size), limits, kImports, std::size(kImports), &testHost);
}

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
  EXPECT_EQ(h.list.text(h.list[0]), "Click (TTA)");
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
      R"({"schema":1,"id":"click","name":"Click","version":"1.0.0","memory":{"linear":16384,"stack":4096}})", m));
  EXPECT_EQ(m.id, "click");
  EXPECT_EQ(m.entry, "app.wasm");
  EXPECT_EQ(m.limits.linearBytes, 16384u);
  EXPECT_EQ(m.limits.stackBytes, 4096u);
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
