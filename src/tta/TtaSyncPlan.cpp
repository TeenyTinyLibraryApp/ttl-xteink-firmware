// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaSyncPlan.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cctype>

#include "tta/TtaLimits.h"
#include "tta/TtaManifest.h"

namespace tta {
namespace {

constexpr size_t kMaxRows = 2u * kMaxApps;
constexpr size_t kMaxReportRows = 32;
constexpr size_t kMaxErrorChars = 120;

uint32_t asBuild(const JsonVariantConst value) { return value.is<uint32_t>() ? value.as<uint32_t>() : 0; }

}  // namespace

bool parseWantedApps(const std::string_view json, std::vector<WantedApp>& out, int32_t* tzMinutes) {
  out.clear();
  if (tzMinutes) *tzMinutes = kNoTimezone;
  JsonDocument filter;
  filter["apps"][0] = true;
  filter["tz_offset_min"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, json.data(), json.size(), DeserializationOption::Filter(filter)) !=
      DeserializationError::Ok) {
    return false;
  }
  const JsonArrayConst rows = doc["apps"].as<JsonArrayConst>();
  if (rows.isNull()) return false;
  if (tzMinutes && doc["tz_offset_min"].is<int32_t>()) {
    const int32_t tz = doc["tz_offset_min"].as<int32_t>();
    if (tz >= -720 && tz <= 840) *tzMinutes = tz;
  }
  for (const JsonObjectConst row : rows) {
    if (out.size() >= kMaxRows) break;
    WantedApp app;
    app.id = row["id"] | "";
    if (!isSafeAppId(app.id)) continue;
    app.serverBuild = asBuild(row["installed_build"]);
    const std::string_view desired = row["desired"] | "";
    if (desired == "uninstall") {
      app.uninstall = true;
    } else if (desired == "install") {
      app.build = asBuild(row["build"]);
      app.size = asBuild(row["size"]);
      app.sha256 = row["sha256"] | "";
      uint8_t digest[32];
      if (app.build == 0 || app.size == 0 || app.size > kMaxPackageBytes || !parseHexDigest(app.sha256, digest))
        continue;
      app.installable = row["installable"] | true;
      app.hasIn = row["in"].is<JsonArrayConst>();
      for (const JsonObjectConst file : row["in"].as<JsonArrayConst>()) {
        InFile in{file["name"] | "", file["size"].as<uint32_t>(), file["sha256"] | ""};
        uint8_t inDigest[32];
        if (app.in.size() < kMaxInFiles && isSafeFileName(in.name) && in.size <= kMaxInFileBytes &&
            parseHexDigest(in.sha256, inDigest)) {
          app.in.push_back(std::move(in));
        }
      }
    } else {
      continue;
    }
    out.push_back(std::move(app));
  }
  return true;
}

SyncAction planApp(const WantedApp& wanted, const uint32_t localBuild, const bool appFolderExists) {
  if (wanted.uninstall) return appFolderExists ? SyncAction::Uninstall : SyncAction::Skip;
  if (!wanted.installable) return SyncAction::Blocked;
  return localBuild >= wanted.build ? SyncAction::Skip : SyncAction::Install;
}

bool serverIsStale(const WantedApp& wanted, const uint32_t localBuild, const bool failed) {
  // An uninstall row only goes away when a report omits the app; every other row wants its build known.
  return wanted.uninstall || failed || wanted.serverBuild != localBuild;
}

std::string buildReportJson(const std::vector<ReportApp>& apps) {
  JsonDocument doc;
  JsonArray list = doc["apps"].to<JsonArray>();
  for (const ReportApp& app : apps) {
    if (list.size() >= kMaxReportRows) break;
    JsonObject row = list.add<JsonObject>();
    row["id"] = app.id;
    row["build"] = app.build;
    if (!app.error.empty()) row["error"] = app.error.substr(0, kMaxErrorChars);
  }
  std::string text;
  serializeJson(doc, text);
  return text;
}

std::string appListUrl(const std::string& server) {
  return server + "/api/device/apps?core=" + std::to_string(kCoreBuild) + "&abi=" + std::to_string(kAbi);
}

std::string appDownloadUrl(const std::string& server, const std::string& id, const uint32_t build) {
  return server + "/api/device/apps/" + id + "/" + std::to_string(build) + "/download";
}

std::string appOutUrl(const std::string& server, const std::string& id, const std::string& name) {
  return server + "/api/device/apps/" + id + "/out?name=" + name;  // ids and names are [A-Za-z0-9._-]
}

std::string appInUrl(const std::string& server, const std::string& id, const std::string& name) {
  return server + "/api/device/apps/" + id + "/in?name=" + name;
}

std::string appReportUrl(const std::string& server) { return server + "/api/device/apps/report"; }

std::string downloadPath(const std::string& id) { return std::string(kAppsRoot) + kDownloadDir + "/" + id + ".tta"; }

}  // namespace tta
