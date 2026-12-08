#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <set>
#include <string>

#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"
#include "tta/TtaPackage.h"
#include "tta/TtaSwap.h"

namespace {

// In-memory app folders ("id/name" -> content tag) with a power cut: after `dieAt` mutations the
// "process" is dead, every later mutation does nothing, and the state stays as it was.
struct FakeFs : tta::SwapFs {
  std::map<std::string, std::string> dirs;
  std::string journalId;
  bool hasJournal = false;
  int ops = 0;
  int dieAt = -1;
  bool dead = false;
  int failRename = -1;  // 0-based index of the rename that fails (a real error, not a power cut)
  int renames = 0;
  bool failRemoveBackup = false;

  bool step() {
    if (dead) return false;
    if (dieAt >= 0 && ops >= dieAt) {
      dead = true;
      return false;
    }
    ++ops;
    return true;
  }
  static std::string key(std::string_view id, const char* name) { return std::string(id) + "/" + name; }

  bool exists(std::string_view id, const char* name) override { return dirs.count(key(id, name)) != 0; }
  bool rename(std::string_view id, const char* from, const char* to) override {
    if (!step()) return false;
    if (renames++ == failRename) return false;
    const auto it = dirs.find(key(id, from));
    if (it == dirs.end() || dirs.count(key(id, to))) return false;
    dirs[key(id, to)] = it->second;
    dirs.erase(it);
    return true;
  }
  bool removeDir(std::string_view id, const char* name) override {
    if (!step()) return false;
    if (failRemoveBackup && std::strcmp(name, tta::kBackupDir) == 0) return false;
    return dirs.erase(key(id, name)) != 0;
  }
  bool setJournal(std::string_view id) override {
    if (!step()) return false;
    journalId = id;
    hasJournal = true;
    return true;
  }
  bool clearJournal() override {
    if (!step()) return false;
    hasJournal = false;
    return true;
  }
  bool journal(std::string& id) override {
    id = journalId;
    return hasJournal;
  }
  // Staging writes (the installer does these with the SD API): two steps, so a cut can leave a partial stage.
  bool stage(std::string_view id, const char* tag) {
    if (!step()) return false;
    dirs[key(id, tta::kStageDir)] = "partial";
    if (!step()) return false;
    dirs[key(id, tta::kStageDir)] = tag;
    return true;
  }
  void revive() {
    dead = false;
    dieAt = -1;
  }
};

// The installer's order: begin, stage, (verify), commit.
bool install(FakeFs& fs, const char* tag) {
  if (!tta::beginSwap(fs, "click")) return false;
  if (!fs.stage("click", tag)) return false;
  return tta::commitSwap(fs, "click");
}

FakeFs withOld() {
  FakeFs fs;
  fs.dirs["click/System"] = "old";
  fs.dirs["click/In"] = "in";
  fs.dirs["click/Out"] = "out";
  return fs;
}

// After recovery: the app is whole (old or new, never partial), data is intact, nothing left over.
void expectConsistent(const FakeFs& fs, const bool hadOld) {
  const auto it = fs.dirs.find("click/System");
  if (it == fs.dirs.end()) {
    EXPECT_FALSE(hadOld) << "an update must never leave the app without System";
  } else {
    EXPECT_TRUE(it->second == "old" || it->second == "new") << it->second;
    if (!hadOld) {
      EXPECT_EQ(it->second, "new");
    }
  }
  EXPECT_EQ(fs.dirs.count("click/System.new"), 0u);
  EXPECT_EQ(fs.dirs.count("click/System.bak"), 0u);
  EXPECT_FALSE(fs.hasJournal);
  if (hadOld) {
    EXPECT_EQ(fs.dirs.at("click/In"), "in");  // In/ and Out/ survive every cut
    EXPECT_EQ(fs.dirs.at("click/Out"), "out");
  }
}

}  // namespace

TEST(TtaSwap, UpdateReplacesSystemAndKeepsData) {
  FakeFs fs = withOld();
  ASSERT_TRUE(install(fs, "new"));
  EXPECT_EQ(fs.dirs.at("click/System"), "new");
  expectConsistent(fs, true);
}

TEST(TtaSwap, FreshInstall) {
  FakeFs fs;
  ASSERT_TRUE(install(fs, "new"));
  EXPECT_EQ(fs.dirs.at("click/System"), "new");
  expectConsistent(fs, false);
}

TEST(TtaSwap, PowerCutAtEveryStepOfAnUpdate) {
  int total = 0;
  {
    FakeFs fs = withOld();
    ASSERT_TRUE(install(fs, "new"));
    total = fs.ops;
  }
  ASSERT_GT(total, 5);
  int kept = 0, updated = 0;
  for (int cut = 0; cut < total; ++cut) {
    SCOPED_TRACE("power cut before mutation " + std::to_string(cut));
    FakeFs fs = withOld();
    fs.dieAt = cut;
    install(fs, "new");
    fs.revive();  // reboot
    ASSERT_TRUE(tta::recoverSwap(fs));
    expectConsistent(fs, true);
    (fs.dirs.at("click/System") == "old" ? kept : updated)++;
  }
  EXPECT_GT(kept, 0);     // early cuts keep the old version...
  EXPECT_GT(updated, 0);  // ...late cuts (after the swap) keep the new one
}

TEST(TtaSwap, PowerCutAtEveryStepOfAFreshInstall) {
  FakeFs probe;
  ASSERT_TRUE(install(probe, "new"));
  for (int cut = 0; cut < probe.ops; ++cut) {
    SCOPED_TRACE("power cut before mutation " + std::to_string(cut));
    FakeFs fs;
    fs.dieAt = cut;
    install(fs, "new");
    fs.revive();
    ASSERT_TRUE(tta::recoverSwap(fs));
    expectConsistent(fs, false);
  }
}

TEST(TtaSwap, PowerCutDuringRecoveryToo) {
  FakeFs probe = withOld();
  ASSERT_TRUE(install(probe, "new"));
  int pairs = 0;
  for (int first = 0; first < probe.ops; ++first) {
    for (int second = 0; second < 6; ++second) {
      FakeFs fs = withOld();
      fs.dieAt = first;
      install(fs, "new");
      fs.revive();
      fs.dieAt = fs.ops + second;  // the power goes again while recovering
      tta::recoverSwap(fs);
      fs.revive();
      ASSERT_TRUE(tta::recoverSwap(fs)) << first << "/" << second;
      expectConsistent(fs, true);
      ++pairs;
    }
  }
  EXPECT_GT(pairs, 30);
}

TEST(TtaSwap, FailedRenameKeepsTheOldVersion) {
  for (int failing = 0; failing < 2; ++failing) {  // rename #0 = System->bak, #1 = new->System
    FakeFs fs = withOld();
    fs.failRename = failing;
    EXPECT_FALSE(install(fs, "new")) << failing;
    EXPECT_EQ(fs.dirs.at("click/System"), "old") << failing;
    expectConsistent(fs, true);
  }
}

TEST(TtaSwap, FailedBackupDeleteStillUpdatesAndRecoversLater) {
  FakeFs fs = withOld();
  fs.failRemoveBackup = true;
  ASSERT_TRUE(install(fs, "new"));
  EXPECT_EQ(fs.dirs.at("click/System"), "new");
  EXPECT_TRUE(fs.hasJournal);  // boot will finish the cleanup
  fs.failRemoveBackup = false;
  ASSERT_TRUE(tta::recoverSwap(fs));
  expectConsistent(fs, true);
  EXPECT_EQ(fs.dirs.at("click/System"), "new");
}

TEST(TtaSwap, AbortRemovesTheStageOnly) {
  FakeFs fs = withOld();
  ASSERT_TRUE(tta::beginSwap(fs, "click"));
  ASSERT_TRUE(fs.stage("click", "new"));
  tta::abortSwap(fs, "click");
  EXPECT_EQ(fs.dirs.at("click/System"), "old");
  expectConsistent(fs, true);
}

TEST(TtaSwap, RecoveryIsANoOpWhenIdleAndIgnoresABadJournal) {
  FakeFs fs = withOld();
  EXPECT_TRUE(tta::recoverSwap(fs));
  EXPECT_EQ(fs.ops, 0);  // idle boot: no mutation
  fs.hasJournal = true;
  fs.journalId = "../etc";
  EXPECT_TRUE(tta::recoverSwap(fs));
  EXPECT_FALSE(fs.hasJournal);
  EXPECT_FALSE(tta::beginSwap(fs, "Bad Id"));
}

TEST(TtaSwap, BeginCleansAStaleStageFromAnEarlierCut) {
  FakeFs fs = withOld();
  fs.dieAt = 3;  // dies while staging
  install(fs, "new");
  fs.revive();  // no recovery run: the next install does it
  ASSERT_TRUE(install(fs, "new"));
  EXPECT_EQ(fs.dirs.at("click/System"), "new");
  expectConsistent(fs, true);
}

namespace {

tta::Manifest manifestFrom(const char* json) {
  tta::Manifest m;
  EXPECT_TRUE(tta::parseManifest(json, m)) << json;
  return m;
}

constexpr uint8_t kWasm[8] = {0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00};
const std::string kHex(64, 'a');

}  // namespace

TEST(TtaPackage, PackageShaIsCheckedOnlyWhenGiven) {
  uint8_t digest[32];
  std::memset(digest, 0xaa, sizeof(digest));
  EXPECT_EQ(tta::checkPackageSha(nullptr, digest), tta::InstallError::None);
  EXPECT_EQ(tta::checkPackageSha(kHex.c_str(), digest), tta::InstallError::None);
  EXPECT_EQ(tta::checkPackageSha(std::string(64, 'A').c_str(), digest), tta::InstallError::None);  // case-insensitive
  EXPECT_EQ(tta::checkPackageSha(std::string(64, 'b').c_str(), digest), tta::InstallError::BadSha);
  EXPECT_EQ(tta::checkPackageSha("abc", digest), tta::InstallError::BadSha);
  EXPECT_EQ(tta::checkPackageSha(std::string(64, 'z').c_str(), digest), tta::InstallError::BadSha);
  EXPECT_EQ(tta::checkPackageSha("", digest), tta::InstallError::BadSha);
}

TEST(TtaPackage, ManifestSha256ParsesOrRejects) {
  tta::Manifest m;
  ASSERT_TRUE(tta::parseManifest(("{\"schema\":1,\"id\":\"a\",\"sha256\":\"" + kHex + "\"}").c_str(), m));
  EXPECT_TRUE(m.hasModuleSha);
  EXPECT_EQ(m.moduleSha[0], 0xaa);
  EXPECT_EQ(m.moduleSha[31], 0xaa);
  ASSERT_TRUE(tta::parseManifest(R"({"schema":1,"id":"a"})", m));
  EXPECT_FALSE(m.hasModuleSha);
  EXPECT_FALSE(tta::parseManifest(R"({"schema":1,"id":"a","sha256":"1234"})", m));
  EXPECT_FALSE(tta::parseManifest(R"({"schema":1,"id":"a","sha256":7})", m));
}

TEST(TtaPackage, ManifestRulesAbiMinCoreAndBuildOrder) {
  const tta::InstalledApp none;
  const tta::InstalledApp v2{true, 2};
  const auto ok = manifestFrom(R"({"schema":1,"id":"a","build":3,"abi":1,"minCore":1})");
  EXPECT_EQ(tta::checkManifest(ok, none, false), tta::InstallError::None);
  EXPECT_EQ(tta::checkManifest(ok, v2, false), tta::InstallError::None);  // 3 > 2: an update
  EXPECT_EQ(tta::checkManifest(manifestFrom(R"({"schema":1,"id":"a","build":2})"), v2, false),
            tta::InstallError::NotNewer);
  EXPECT_EQ(tta::checkManifest(manifestFrom(R"({"schema":1,"id":"a","build":1})"), v2, false),
            tta::InstallError::NotNewer);
  EXPECT_EQ(tta::checkManifest(manifestFrom(R"({"schema":1,"id":"a","build":1})"), v2, true), tta::InstallError::None);
  EXPECT_EQ(tta::checkManifest(manifestFrom(R"({"schema":1,"id":"a","build":9,"minCore":5})"), none, false),
            tta::InstallError::NeedsUpdate);
  EXPECT_EQ(tta::checkManifest(manifestFrom(R"({"schema":1,"id":"a","build":9,"abi":3})"), none, true),
            tta::InstallError::NeedsUpdate);  // `force` never overrides the core check
}

TEST(TtaPackage, ModuleRules) {
  uint8_t digest[32];
  std::memset(digest, 0xaa, sizeof(digest));
  const auto plain = manifestFrom(R"({"schema":1,"id":"a"})");
  const auto hashed = manifestFrom(("{\"schema\":1,\"id\":\"a\",\"sha256\":\"" + kHex + "\"}").c_str());
  EXPECT_EQ(tta::checkModule(plain, 300, 631, kWasm, 8, digest), tta::InstallError::None);
  EXPECT_EQ(tta::checkModule(hashed, 300, 631, kWasm, 8, digest), tta::InstallError::None);
  uint8_t other[32] = {};
  EXPECT_EQ(tta::checkModule(hashed, 300, 631, kWasm, 8, other), tta::InstallError::BadModule);  // sha mismatch
  EXPECT_EQ(tta::checkModule(plain, 300, 0, kWasm, 8, digest), tta::InstallError::TooBig);
  EXPECT_EQ(tta::checkModule(plain, 300, tta::kMaxModuleBytes + 1, kWasm, 8, digest), tta::InstallError::TooBig);
  EXPECT_EQ(tta::checkModule(plain, 20 * 1024, tta::kMaxModuleBytes, kWasm, 8, digest),
            tta::InstallError::TooBig);  // 68 KB together
  EXPECT_EQ(tta::checkModule(plain, tta::kMaxManifestBytes, tta::kMaxModuleBytes, kWasm, 8, digest),
            tta::InstallError::None);  // 52 KB
  const uint8_t junk[8] = {'P', 'K', 3, 4, 0, 0, 0, 0};
  EXPECT_EQ(tta::checkModule(plain, 300, 631, junk, 8, digest), tta::InstallError::BadModule);
  const uint8_t v2[8] = {0x00, 0x61, 0x73, 0x6d, 0x02, 0x00, 0x00, 0x00};
  EXPECT_EQ(tta::checkModule(plain, 300, 631, v2, 8, digest), tta::InstallError::BadModule);
  EXPECT_EQ(tta::checkModule(plain, 300, 631, kWasm, 4, digest), tta::InstallError::BadModule);  // too short
}

TEST(TtaPackage, EveryErrorHasAMessage) {
  for (int i = 0; i <= static_cast<int>(tta::InstallError::Interrupted); ++i) {
    const char* text = tta::installErrorText(static_cast<tta::InstallError>(i));
    ASSERT_NE(text, nullptr);
    EXPECT_GT(std::strlen(text), 1u);
  }
}
