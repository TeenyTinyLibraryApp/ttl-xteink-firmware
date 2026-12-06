// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaManifest.h"

#include <ArduinoJson.h>

#include "tta/TtaLimits.h"

namespace tta {

bool parseManifest(const std::string_view json, Manifest& out) {
  JsonDocument doc;
  if (json.size() > kMaxManifestBytes || deserializeJson(doc, json.data(), json.size())) return false;
  if (doc["schema"].as<int>() != 1) return false;
  Manifest manifest;
  manifest.id = doc["id"] | "";
  manifest.name = doc["name"] | manifest.id.c_str();
  manifest.version = doc["version"] | "";
  manifest.entry = doc["entry"] | "app.wasm";
  if (!isSafeAppId(manifest.id) || !isSafeFileName(manifest.entry) || manifest.name.size() > 32 ||
      manifest.version.size() > 15) {
    return false;
  }
  manifest.limits.linearBytes =
      clampBytes(doc["memory"]["linear"].as<uint32_t>(), kMinLinearBytes, kMaxLinearBytes, kDefaultLinearBytes);
  manifest.limits.stackBytes =
      clampBytes(doc["memory"]["stack"].as<uint32_t>(), kMinStackBytes, kMaxStackBytes, kDefaultStackBytes);
  out = std::move(manifest);
  return true;
}

}  // namespace tta
