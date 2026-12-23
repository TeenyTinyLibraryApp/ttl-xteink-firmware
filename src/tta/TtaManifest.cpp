// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaManifest.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <iterator>

#include "tta/TtaLimits.h"

namespace tta {
namespace {

struct PermissionName {
  const char* name;
  uint16_t bit;
};
constexpr PermissionName kPermissionNames[] = {
    {"ui", kPermUi},          {"input", kPermInput},        {"store", kPermStore},
    {"in.read", kPermInRead}, {"out.write", kPermOutWrite}, {"view", kPermView},
    {"stats", kPermStats},    {"clock", kPermClock},        {"net.fetch", kPermFetch},
};

// Names -> bits; false on an unknown name, a non-string entry or a non-list value (missing = none).
bool parsePermissions(const JsonVariantConst value, uint16_t& bits) {
  bits = 0;
  if (value.isNull()) return true;
  if (!value.is<JsonArrayConst>()) return false;
  for (const JsonVariantConst item : value.as<JsonArrayConst>()) {
    const char* name = item.as<const char*>();
    if (!name) return false;
    const auto it = std::find_if(std::begin(kPermissionNames), std::end(kPermissionNames),
                                 [name](const PermissionName& p) { return std::string_view(name) == p.name; });
    if (it == std::end(kPermissionNames)) return false;
    bits |= it->bit;
  }
  return true;
}

// MVP: surfaces omitted or {"page": true}; any other surface is a later core's job.
bool pageOnly(const JsonVariantConst surfaces) {
  if (surfaces.isNull()) return true;
  const JsonObjectConst object = surfaces.as<JsonObjectConst>();
  if (object.isNull() || !object["page"].as<bool>()) return false;
  // cppcheck-suppress useStlAlgorithm ; ArduinoJson iterators have no iterator_traits
  for (const JsonPairConst pair : object) {
    const JsonVariantConst value = pair.value();
    const bool declared = value.is<bool>() ? value.as<bool>() : !value.isNull();
    if (declared && pair.key() != "page") return false;
  }
  return true;
}

}  // namespace

bool parseHexDigest(const std::string_view hex, uint8_t (&out)[32]) {
  if (hex.size() != 64) return false;
  for (size_t i = 0; i < 64; ++i) {
    const char c = hex[i];
    const int digit = (c >= '0' && c <= '9')   ? c - '0'
                      : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                      : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                               : -1;
    if (digit < 0) return false;
    out[i / 2] = static_cast<uint8_t>(i % 2 == 0 ? digit << 4 : out[i / 2] | digit);
  }
  return true;
}

bool parseManifest(const std::string_view json, Manifest& out) {
  JsonDocument doc;
  if (json.size() > kMaxManifestBytes || deserializeJson(doc, json.data(), json.size())) return false;
  if (doc["schema"].as<int>() != 1) return false;
  Manifest manifest;
  manifest.id = doc["id"] | "";
  manifest.name = doc["name"] | manifest.id.c_str();
  manifest.version = doc["version"] | "";
  manifest.summary = doc["summary"] | (doc["description"] | "");
  manifest.icon = doc["icon"] | "";
  manifest.entry = doc["entry"] | "app.wasm";
  const int64_t build = doc["build"].as<int64_t>();
  const int64_t minCore = doc["minCore"].as<int64_t>();
  const int64_t abi = doc["abi"].isNull() ? 1 : doc["abi"].as<int64_t>();
  if (!isSafeAppId(manifest.id) || !isSafeFileName(manifest.entry) || manifest.name.empty() ||
      manifest.name.size() > 32 || manifest.version.size() > 15 || manifest.summary.size() > 48 ||
      manifest.icon.size() > 12 || build < 0 || build > UINT32_MAX || minCore < 0 || minCore > UINT16_MAX || abi < 1 ||
      abi > UINT8_MAX || !parsePermissions(doc["permissions"], manifest.permissions) || !pageOnly(doc["surfaces"])) {
    return false;
  }
  if (!doc["sha256"].isNull() && !doc["sha256"].is<const char*>()) return false;
  const char* moduleSha = doc["sha256"] | "";
  manifest.hasModuleSha = moduleSha[0] != '\0';
  manifest.badgeCount = doc["badge"] == "count";
  manifest.backInApp = doc["back"] == "app";
  manifest.feedApp = doc["feedApp"].is<bool>() && doc["feedApp"].as<bool>();
  if (manifest.hasModuleSha && !parseHexDigest(moduleSha, manifest.moduleSha)) return false;
  manifest.build = static_cast<uint32_t>(build);
  manifest.minCore = static_cast<uint16_t>(minCore);
  manifest.abi = static_cast<uint8_t>(abi);
  manifest.limits.linearBytes =
      clampBytes(doc["memory"]["linear"].as<uint32_t>(), kMinLinearBytes, kMaxLinearBytes, kDefaultLinearBytes);
  manifest.limits.stackBytes =
      clampBytes(doc["memory"]["stack"].as<uint32_t>(), kMinStackBytes, kMaxStackBytes, kDefaultStackBytes);
  out = std::move(manifest);
  return true;
}

AppStatus appStatus(const Manifest& manifest, const uint32_t systemBytes) {
  if (systemBytes > kMaxAppBytes) return AppStatus::TooBig;
  if (manifest.minCore > kCoreBuild || manifest.abi > kAbi) return AppStatus::NeedsUpdate;
  return AppStatus::Ok;
}

}  // namespace tta
