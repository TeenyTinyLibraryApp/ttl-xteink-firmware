// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaPackage.h"

#include <cstring>

#include "tta/TtaLimits.h"

namespace tta {
namespace {

constexpr const char* kErrorText[] = {
    "ok",
    "package not found",
    "package or app too big",
    "not a valid .tta package",
    "package checksum does not match",
    "app.json is invalid",
    "needs a firmware update",
    "app.wasm is broken",
    "same or newer version installed",
    "16 apps are installed already",
    "not enough memory",
    "could not write to the SD card",
    "interrupted (test)",
};
static_assert(sizeof(kErrorText) / sizeof(kErrorText[0]) == static_cast<size_t>(InstallError::Interrupted) + 1,
              "one message per InstallError");

constexpr uint8_t kWasmHeader[8] = {0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00};

}  // namespace

const char* installErrorText(const InstallError error) { return kErrorText[static_cast<size_t>(error)]; }

InstallError checkPackageSha(const char* expectedHex, const uint8_t (&digest)[32]) {
  if (!expectedHex) return InstallError::None;
  uint8_t expected[32];
  return parseHexDigest(expectedHex, expected) && std::memcmp(expected, digest, sizeof(expected)) == 0
             ? InstallError::None
             : InstallError::BadSha;
}

InstallError checkManifest(const Manifest& manifest, const InstalledApp& installed, const bool force) {
  if (appStatus(manifest, 0) != AppStatus::Ok) return InstallError::NeedsUpdate;
  if (installed.present && !force && manifest.build <= installed.build) return InstallError::NotNewer;
  return InstallError::None;
}

InstallError checkModule(const Manifest& manifest, const uint32_t manifestBytes, const uint32_t moduleBytes,
                         const uint8_t* head, const size_t headBytes, const uint8_t (&digest)[32]) {
  if (moduleBytes == 0 || moduleBytes > kMaxModuleBytes || manifestBytes + moduleBytes > kMaxAppBytes) {
    return InstallError::TooBig;
  }
  if (headBytes < sizeof(kWasmHeader) || std::memcmp(head, kWasmHeader, sizeof(kWasmHeader)) != 0) {
    return InstallError::BadModule;
  }
  if (manifest.hasModuleSha && std::memcmp(manifest.moduleSha, digest, sizeof(digest)) != 0) {
    return InstallError::BadModule;
  }
  return InstallError::None;
}

}  // namespace tta
