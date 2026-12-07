// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>

#include "tta/TtaManifest.h"

// .tta package rules (pure, host-tested). A .tta is a zip: app.json + the entry module (app.wasm, or
// System/app.wasm). The installer (TtaInstaller.cpp) reads the zip; this file only decides.
namespace tta {

enum class InstallError : uint8_t {
  None,
  NotFound,     // package file missing or empty
  TooBig,       // package, manifest, module or System/ over its cap
  BadPackage,   // not a zip, missing or unreadable member, too many entries
  BadSha,       // package sha256 differs from the expected value
  BadManifest,  // app.json invalid
  NeedsUpdate,  // abi or minCore newer than this firmware
  BadModule,    // not a wasm module, or its sha256 differs from the manifest's
  NotNewer,     // installed build is the same or newer
  Full,         // 16 apps installed already
  NoMemory,
  WriteFailed,  // SD write or rename failed (the old version is kept)
  Interrupted,  // simulator power-cut test
};

const char* installErrorText(InstallError error);

struct InstalledApp {
  bool present = false;
  uint32_t build = 0;
};

// Package-level sha: `expectedHex` is the catalog / sidecar value (nullptr = not checked).
InstallError checkPackageSha(const char* expectedHex, const uint8_t (&digest)[32]);
// abi / minCore against this core, and the build order against what is installed (`force` skips it).
InstallError checkManifest(const Manifest& manifest, const InstalledApp& installed, bool force);
// Module bytes as staged: size caps (with app.json), the "\0asm" v1 header, and the manifest's sha256.
InstallError checkModule(const Manifest& manifest, uint32_t manifestBytes, uint32_t moduleBytes, const uint8_t* head,
                         size_t headBytes, const uint8_t (&digest)[32]);

}  // namespace tta
