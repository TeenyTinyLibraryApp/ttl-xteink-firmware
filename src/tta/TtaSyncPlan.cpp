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

constexpr size_t kMaxNoteChars = 120;
constexpr size_t kMaxVersionChars = 16;

std::string clipped(const JsonVariantConst value, const size_t cap) {
  std::string text = value | "";
  if (text.size() > cap) text.resize(cap);
  return text;
}

void parseUpdates(const JsonVariantConst block, Updates& out) {
  out.firmwareVersion = clipped(block["firmware"]["version"], kMaxVersionChars);
  out.firmwareNotes = clipped(block["firmware"]["notes"], kMaxNoteChars);
  for (const JsonObjectConst row : block["apps"].as<JsonArrayConst>()) {
    if (out.apps.size() >= kMaxApps) break;
    AppOffer offer{row["id"] | "",
                   asBuild(row["build"]),
                   asBuild(row["size"]),
                   row["sha256"] | "",
                   clipped(row["version"], kMaxVersionChars),
                   clipped(row["notes"], kMaxNoteChars)};
    uint8_t digest[32];
    if (!isSafeAppId(offer.id) || offer.build == 0 || offer.size == 0 || offer.size > kMaxPackageBytes ||
        !parseHexDigest(offer.sha256, digest)) {
      continue;
    }
    out.apps.push_back(std::move(offer));
  }
}

}  // namespace

bool parseWantedApps(const std::string_view json, std::vector<WantedApp>& out, int32_t* tzMinutes, Updates* updates) {
  out.clear();
  if (tzMinutes) *tzMinutes = kNoTimezone;
  if (updates) *updates = {};
  JsonDocument filter;
  filter["apps"][0] = true;
  filter["tz_offset_min"] = true;
  if (updates) filter["updates"] = true;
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
  if (updates) parseUpdates(doc["updates"], *updates);
  return true;
}

std::vector<AppPin> parsePins(const std::string_view text) {
  std::vector<AppPin> pins;
  size_t start = 0;
  while (start < text.size() && pins.size() < kMaxApps) {
    size_t end = text.find('\n', start);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = text.substr(start, end - start);
    start = end + 1;
    const size_t tab = line.find('\t');
    if (tab == std::string_view::npos) continue;
    AppPin pin{std::string(line.substr(0, tab)), 0};
    for (const char c : line.substr(tab + 1)) {
      if (c < '0' || c > '9' || pin.build > 100000000u) break;
      pin.build = pin.build * 10 + static_cast<uint32_t>(c - '0');
    }
    if (isSafeAppId(pin.id) && pin.build > 0) pins.push_back(std::move(pin));
  }
  return pins;
}

std::string formatPins(const std::vector<AppPin>& pins) {
  std::string text;
  for (const AppPin& pin : pins) text += pin.id + "\t" + std::to_string(pin.build) + "\n";
  return text;
}

bool applyPins(std::vector<WantedApp>& wanted, const Updates& updates, std::vector<AppPin>& pins) {
  const size_t before = pins.size();
  pins.erase(std::remove_if(pins.begin(), pins.end(),
                            [&](const AppPin& pin) {
                              const auto app = std::find_if(wanted.begin(), wanted.end(), [&](const WantedApp& w) {
                                return w.id == pin.id && !w.uninstall;
                              });
                              if (app == wanted.end() || app->build >= pin.build) return true;  // caught up or gone
                              const auto offer = std::find_if(
                                  updates.apps.begin(), updates.apps.end(),
                                  [&](const AppOffer& o) { return o.id == pin.id && o.build == pin.build; });
                              if (offer == updates.apps.end()) return true;  // no longer offered for this core
                              app->build = offer->build;
                              app->size = offer->size;
                              app->sha256 = offer->sha256;
                              app->installable = true;
                              return false;
                            }),
             pins.end());
  return pins.size() != before;
}

SyncAction planApp(const WantedApp& wanted, const uint32_t localBuild, const bool appFolderExists,
                   const bool removedHere) {
  if (wanted.uninstall) return appFolderExists ? SyncAction::Uninstall : SyncAction::Skip;
  if (removedHere) return SyncAction::Skip;
  if (!wanted.installable) return SyncAction::Blocked;
  return localBuild >= wanted.build ? SyncAction::Skip : SyncAction::Install;
}

bool wantsInstall(const std::vector<WantedApp>& wanted, const std::string_view id) {
  return std::any_of(wanted.begin(), wanted.end(),
                     [id](const WantedApp& app) { return !app.uninstall && app.id == id; });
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
    if (app.removed) row["removed"] = true;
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
