// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaAppHook.h"

#include <Arduino.h>
#include <HalStorage.h>

#include <memory>

#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#include "ttl/TtlSystemFiles.h"

namespace tta {
namespace {

constexpr uint32_t kHookBudgetMs = 15000;  // a hook parses files (SD reads count); no screen waits on it

uint32_t clockMs() { return millis(); }

}  // namespace

const char* loadAppVm(const std::string& appId, Vm& vm, HostState& host, Manifest& manifest,
                      const uint32_t callBudgetMs) {
  std::unique_ptr<uint8_t[]> code;
  uint32_t size = 0;
  if (const char* error = loadApp(appId, manifest, code, size)) return error;
  const uint32_t vmBytes = size + manifest.limits.linearBytes + manifest.limits.stackBytes + kVmOverheadBytes;
  if (vmBytes > kMaxVmBytes ||
      ESP.getFreeHeap() < vmHeapBytes(manifest.limits.linearBytes, manifest.limits.stackBytes) ||
      !ttl::ttlHeapHasRoom(manifest.limits.linearBytes + 1024)) {
    return kHookNoMemory;
  }
  Storage.mkdir(appPath(appId, "Out").c_str());
  engine::settle();  // counters current before the app reads them
  host.appId = appId;
  host.statePath = appPath(appId, "Out", "state.json");
  host.badgeCount = manifest.badgeCount;
  host.backInApp = manifest.backInApp;
  manifest.limits.callBudgetMs = callBudgetMs;
  Vm::setClock(clockMs);
  size_t importCount = 0;
  const HostImport* imports = hostImports(importCount);
  if (!vm.load(std::move(code), size, manifest.limits, imports, importCount, manifest.permissions, &host)) {
    return vm.error() ? vm.error() : "load failed";
  }
  return nullptr;
}

bool runAppHook(const std::string& appId, const char* exportName, const int32_t* args, const uint32_t argc,
                int32_t& result, std::string& error) {
  result = 0;
  error.clear();
  Vm vm;
  HostState host;
  Manifest manifest;
  if (const char* reason = loadAppVm(appId, vm, host, manifest, kHookBudgetMs)) {
    error = reason;
    return false;
  }
  if (!vm.call(Export::Init) || !vm.call(exportName, args, argc, &result)) {
    error = vm.error() ? vm.error() : "call failed";
    return false;
  }
  flushValues(host);
  return true;
}

}  // namespace tta
