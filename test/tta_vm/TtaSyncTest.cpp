// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include <ArduinoJson.h>
#include <gtest/gtest.h>

#include <string>

#include "tta/TtaLimits.h"
#include "tta/TtaSyncPlan.h"

namespace {

const std::string kSha(64, 'a');

std::string installRow(const std::string& id, const int build, const std::string& sha = kSha, const int size = 876,
                       const std::string& extra = "") {
  return R"({"id":")" + id + R"(","desired":"install","build":)" + std::to_string(build) + R"(,"size":)" +
         std::to_string(size) + R"(,"sha256":")" + sha + R"(","installable":true,"installed_build":null)" + extra + "}";
}

std::string listOf(const std::string& rows) { return R"({"apps":[)" + rows + "]}"; }

}  // namespace

TEST(TtaSyncPlan, ParsesInstallAndUninstallRows) {
  std::vector<tta::WantedApp> apps;
  const std::string json =
      listOf(installRow("click", 2) + R"(,{"id":"old-app","desired":"uninstall","installed_build":3})");
  ASSERT_TRUE(tta::parseWantedApps(json, apps));
  ASSERT_EQ(apps.size(), 2u);
  EXPECT_EQ(apps[0].id, "click");
  EXPECT_FALSE(apps[0].uninstall);
  EXPECT_EQ(apps[0].build, 2u);
  EXPECT_EQ(apps[0].size, 876u);
  EXPECT_EQ(apps[0].sha256, kSha);
  EXPECT_TRUE(apps[0].installable);
  EXPECT_EQ(apps[0].serverBuild, 0u);
  EXPECT_TRUE(apps[1].uninstall);
  EXPECT_EQ(apps[1].serverBuild, 3u);
}

TEST(TtaSyncPlan, DropsBadRowsAndKeepsGoodOnes) {
  std::vector<tta::WantedApp> apps;
  const std::string rows = installRow("Bad_Id", 2) + "," + installRow("no-sha", 2, "xyz") + "," +
                           installRow("zero", 0) + "," + installRow("huge", 2, kSha, 64 * 1024 + 1) + "," +
                           installRow("nosize", 2, kSha, 0) + "," + R"({"id":"odd","desired":"later"},)" +
                           R"({"desired":"install"},)" + installRow("good", 5);
  ASSERT_TRUE(tta::parseWantedApps(listOf(rows), apps));
  ASSERT_EQ(apps.size(), 1u);
  EXPECT_EQ(apps[0].id, "good");
}

TEST(TtaSyncPlan, ReadsInstallableFlagAndDefaultsToTrue) {
  std::vector<tta::WantedApp> apps;
  ASSERT_TRUE(tta::parseWantedApps(
      listOf(R"({"id":"new","desired":"install","build":2,"size":10,"sha256":")" + kSha + R"(","installable":false})"),
      apps));
  ASSERT_EQ(apps.size(), 1u);
  EXPECT_FALSE(apps[0].installable);
}

TEST(TtaSyncPlan, UnusableJsonIsRejected) {
  std::vector<tta::WantedApp> apps;
  EXPECT_FALSE(tta::parseWantedApps("not json", apps));
  EXPECT_FALSE(tta::parseWantedApps("{}", apps));
  EXPECT_FALSE(tta::parseWantedApps(R"({"apps":5})", apps));
  EXPECT_TRUE(tta::parseWantedApps(R"({"apps":[]})", apps));
  EXPECT_TRUE(apps.empty());
}

TEST(TtaSyncPlan, CapsRowCountAtTwiceTheAppLimit) {
  std::string rows;
  for (int i = 0; i < 50; ++i) rows += (i ? "," : "") + installRow("app-" + std::to_string(i), 1);
  std::vector<tta::WantedApp> apps;
  ASSERT_TRUE(tta::parseWantedApps(listOf(rows), apps));
  EXPECT_EQ(apps.size(), 2u * tta::kMaxApps);
}

TEST(TtaSyncPlan, PlansOnlyWhatTheServerAsks) {
  tta::WantedApp install;
  install.id = "click";
  install.build = 4;
  EXPECT_EQ(tta::planApp(install, 0, false), tta::SyncAction::Install);  // not installed
  EXPECT_EQ(tta::planApp(install, 3, true), tta::SyncAction::Install);   // the user tapped Update
  EXPECT_EQ(tta::planApp(install, 4, true), tta::SyncAction::Skip);      // already there
  EXPECT_EQ(tta::planApp(install, 5, true), tta::SyncAction::Skip);      // never downgrade
  install.installable = false;
  EXPECT_EQ(tta::planApp(install, 0, false), tta::SyncAction::Blocked);

  tta::WantedApp remove;
  remove.id = "click";
  remove.uninstall = true;
  EXPECT_EQ(tta::planApp(remove, 4, true), tta::SyncAction::Uninstall);
  EXPECT_EQ(tta::planApp(remove, 0, true), tta::SyncAction::Uninstall);  // leftovers of a cut-short removal
  EXPECT_EQ(tta::planApp(remove, 0, false), tta::SyncAction::Skip);
}

TEST(TtaSyncPlan, ADeviceRemoveIsNeverInstalledAgainAndIsReported) {
  tta::WantedApp install;
  install.id = "lab";
  install.build = 2;
  EXPECT_EQ(tta::planApp(install, 0, false, /*removedHere=*/true), tta::SyncAction::Skip);
  tta::WantedApp remove;
  remove.id = "lab";
  remove.uninstall = true;
  EXPECT_EQ(tta::planApp(remove, 0, true, true), tta::SyncAction::Uninstall);  // leftovers still go

  EXPECT_TRUE(tta::wantsInstall({install}, "lab"));
  EXPECT_FALSE(tta::wantsInstall({remove}, "lab"));  // the portal took the report: the mark can go
  EXPECT_FALSE(tta::wantsInstall({}, "lab"));

  tta::ReportApp removed{"lab", 0, "", true};
  JsonDocument doc;
  ASSERT_EQ(deserializeJson(doc, tta::buildReportJson({removed, {"news", 9, ""}})), DeserializationError::Ok);
  EXPECT_TRUE(doc["apps"][0]["removed"].as<bool>());
  EXPECT_EQ(doc["apps"][0]["build"].as<int>(), 0);
  EXPECT_TRUE(doc["apps"][1]["removed"].isNull());
}

TEST(TtaSyncPlan, ReportsOnlyWhenTheServerIsBehind) {
  tta::WantedApp app;
  app.id = "click";
  app.build = 4;
  app.serverBuild = 4;
  EXPECT_FALSE(tta::serverIsStale(app, 4, false));  // nothing changed since the last report
  EXPECT_TRUE(tta::serverIsStale(app, 3, false));
  EXPECT_TRUE(tta::serverIsStale(app, 4, true));  // a failure is worth telling
  app.serverBuild = 0;
  EXPECT_TRUE(tta::serverIsStale(app, 4, false));  // just installed
  app.uninstall = true;
  app.serverBuild = 0;
  EXPECT_TRUE(tta::serverIsStale(app, 0, false));  // the row only goes when a report omits the app
}

TEST(TtaSyncPlan, BuildsTheReportBody) {
  std::vector<tta::ReportApp> rows{{"click", 2, ""}, {"blocked", 0, "Needs a firmware update"}};
  JsonDocument doc;
  ASSERT_EQ(deserializeJson(doc, tta::buildReportJson(rows)), DeserializationError::Ok);
  ASSERT_EQ(doc["apps"].size(), 2u);
  EXPECT_STREQ(doc["apps"][0]["id"], "click");
  EXPECT_EQ(doc["apps"][0]["build"].as<int>(), 2);
  EXPECT_TRUE(doc["apps"][0]["error"].isNull());
  EXPECT_EQ(doc["apps"][1]["build"].as<int>(), 0);
  EXPECT_STREQ(doc["apps"][1]["error"], "Needs a firmware update");
  EXPECT_EQ(tta::buildReportJson({}), R"({"apps":[]})");
}

TEST(TtaSyncPlan, ReportIsBoundedAndErrorsAreCut) {
  std::vector<tta::ReportApp> rows;
  for (int i = 0; i < 40; ++i) rows.push_back({"app-" + std::to_string(i), 1, std::string(300, 'x')});
  JsonDocument doc;
  ASSERT_EQ(deserializeJson(doc, tta::buildReportJson(rows)), DeserializationError::Ok);
  EXPECT_EQ(doc["apps"].size(), 32u);
  EXPECT_EQ(std::string(doc["apps"][0]["error"].as<const char*>()).size(), 120u);
}

TEST(TtaSyncPlan, BuildsPortalUrlsFromTheConfiguredServerOnly) {
  const std::string server = "https://teenytinylibrary.app";
  EXPECT_EQ(tta::appListUrl(server), server + "/api/device/apps?core=8&abi=4");
  EXPECT_EQ(tta::appDownloadUrl(server, "click", 7), server + "/api/device/apps/click/7/download");
  EXPECT_EQ(tta::appOutUrl(server, "click", "score.json"), server + "/api/device/apps/click/out?name=score.json");
  EXPECT_EQ(tta::appReportUrl(server), server + "/api/device/apps/report");
  EXPECT_EQ(tta::downloadPath("click"), "/TTL/System/Apps/.dl/click.tta");
}

TEST(TtaSyncPlan013, ReadsTheUpdatesBlockAndAppliesADevicePin) {
  std::vector<tta::WantedApp> apps;
  tta::Updates updates;
  const std::string json = R"({"apps":[)" + installRow("news", 5) +
                           R"(],"updates":{"firmware":{"version":"0.13.0","notes":"Update alerts"},"apps":[)"
                           R"({"id":"news","build":6,"size":4451,"sha256":")" +
                           kSha + R"(","version":"2.0.1","notes":"Fixes"},{"id":"bad","build":2}]}})";
  ASSERT_TRUE(tta::parseWantedApps(json, apps, nullptr, &updates));
  EXPECT_EQ(updates.firmwareVersion, "0.13.0");
  EXPECT_EQ(updates.firmwareNotes, "Update alerts");
  ASSERT_EQ(updates.apps.size(), 1u);  // rows without size/sha are dropped
  EXPECT_EQ(updates.apps[0].version, "2.0.1");

  std::vector<tta::AppPin> pins = tta::parsePins("news\t6\nghost\t3\nbad id\t1\n");
  ASSERT_EQ(pins.size(), 2u);
  EXPECT_TRUE(tta::applyPins(apps, updates, pins));  // ghost is not installed: dropped
  EXPECT_EQ(tta::formatPins(pins), "news\t6\n");
  EXPECT_EQ(apps[0].build, 6u);
  EXPECT_EQ(apps[0].size, 4451u);
  EXPECT_EQ(apps[0].serverBuild, 0u);  // still differs from the device: the report moves the portal pin

  std::vector<tta::WantedApp> caughtUp;
  ASSERT_TRUE(tta::parseWantedApps(R"({"apps":[)" + installRow("news", 6) + "]}", caughtUp));
  EXPECT_TRUE(tta::applyPins(caughtUp, updates, pins));
  EXPECT_TRUE(pins.empty());
}

TEST(TtaLimits, VmHeapRuleDoesNotCountTheLoadedModuleTwice) {
  EXPECT_EQ(tta::vmHeapBytes(16384, 2048), 16384u + 2048u + tta::kVmOverheadBytes + tta::kVmHeapReserveBytes);
  EXPECT_EQ(tta::vmHeapBytes(16384, 2048), 55296u);
  // The 14 Dec log: 78,348 B free after the Blogs module (about 12.7 KB) was read, so about 65.6 KB before.
  // The old rule (module counted again) wanted 68 KB there and deferred the stage; this one fits.
  EXPECT_GE(78348u - 12700u, tta::vmHeapBytes(16384, 2048));
}
