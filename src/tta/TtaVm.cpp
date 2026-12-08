// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "tta/TtaVm.h"

#include <tta_wasm3_ext.h>
#include <wasm3.h>

#include <algorithm>
#include <iterator>
#include <utility>

namespace tta {
namespace {

constexpr const char* kModule = "ttl";
constexpr const char* kExportNames[] = {"tta_init", "tta_on_button", "tta_on_draw", "tta_on_exit"};
constexpr uint32_t kExportArgc[] = {0, 2, 0, 0};  // tta_on_button(id, kind)
static_assert(std::size(kExportNames) == static_cast<size_t>(Export::Count), "one name per Export");
static_assert(std::size(kExportArgc) == static_cast<size_t>(Export::Count), "one arity per Export");

IM3Runtime asRuntime(void* runtime) { return static_cast<IM3Runtime>(runtime); }

ClockFn gClock = nullptr;

// One trampoline for every import: unpacks i32 args, calls the table row, packs the i32 result.
m3ApiRawFunction(hostTrampoline) {
  const auto* import = static_cast<const HostImport*>(_ctx->userdata);
  // Slot layout: [result][arg0][arg1]...; an i32 sits in the low half of each 64-bit slot.
  auto* result = reinterpret_cast<int32_t*>(_sp++);
  int32_t args[kMaxImportArgs] = {};
  for (uint8_t i = 0; i < import->argc; ++i) args[i] = static_cast<int32_t>(static_cast<uint32_t>(*_sp++));
  HostCall call{m3_GetUserData(runtime), static_cast<uint8_t*>(_mem), tta_m3_MemoryLength(runtime)};
  *result = import->fn(call, args);
  return call.trap ? m3Err_trapAbort : m3Err_none;
}

}  // namespace

uint8_t* HostCall::bytes(const int32_t ptr, const int32_t len) {
  if (ptr < 0 || len < 0 || static_cast<uint64_t>(ptr) + static_cast<uint64_t>(len) > memorySize) {
    trap = true;
    return nullptr;
  }
  return memory + ptr;
}

bool Vm::fail(const char* error) {
  reset();
  error_ = error ? error : "error";
  return false;
}

bool Vm::load(std::unique_ptr<uint8_t[]> code, const uint32_t size, const VmLimits& limits, const HostImport* imports,
              const size_t importCount, const uint16_t granted, void* user) {
  reset();
  error_ = nullptr;
  callBudgetMs_ = limits.callBudgetMs;
  code_ = std::move(code);
  IM3Environment environment = m3_NewEnvironment();
  if (!environment) return fail("out of memory");
  environment_ = environment;
  IM3Runtime runtime = m3_NewRuntime(environment, limits.stackBytes, user);
  if (!runtime) return fail("out of memory");
  runtime_ = runtime;
  tta_m3_SetMemoryLimit(runtime, limits.linearBytes);  // before the module allocates its memory

  IM3Module module = nullptr;
  M3Result result = m3_ParseModule(environment, &module, code_.get(), size);
  if (result) return fail(result);
  result = m3_LoadModule(runtime, module);
  if (result) {
    m3_FreeModule(module);
    return fail(result);
  }
  for (size_t i = 0; i < importCount; ++i) {
    const HostImport& import = imports[i];
    if (import.argc > kMaxImportArgs) return fail("bad import table");
    if (import.permission != 0 && (import.permission & granted) == 0) continue;  // denied: stays unlinked
    result = m3_LinkRawFunctionEx(module, kModule, import.name, import.signature, &hostTrampoline, &import);
    if (result && result != m3Err_functionLookupFailed) return fail(result);  // unused imports are fine
  }
  for (size_t i = 0; i < std::size(kExportNames); ++i) {
    IM3Function function = nullptr;
    exports_[i] = m3_FindFunction(&function, runtime, kExportNames[i]) ? nullptr : function;
  }
  return true;
}

bool Vm::invoke(void* function, const int32_t* args, const uint32_t argc, int32_t* result) {
  auto* fn = static_cast<IM3Function>(function);
  if (m3_GetArgCount(fn) != argc) return fail("bad export signature");
  const void* argPtrs[kMaxImportArgs] = {};
  for (uint32_t i = 0; i < argc && i < kMaxImportArgs; ++i) argPtrs[i] = &args[i];
  tta_m3_SetDeadline(gClock, callBudgetMs_);
  M3Result status = m3_Call(fn, argc, argPtrs);
  tta_m3_SetDeadline(nullptr, 0);
  if (status) return fail(status);
  if (result && m3_GetRetCount(fn) == 1) {
    const void* retPtrs[] = {result};
    status = m3_GetResults(fn, 1, retPtrs);
    if (status) return fail(status);
  }
  return true;
}

bool Vm::call(const Export which, const int32_t a, const int32_t b) {
  if (!runtime_) return false;
  void* function = exports_[static_cast<size_t>(which)];
  if (!function) return true;  // optional export
  const int32_t args[] = {a, b};
  return invoke(function, args, kExportArgc[static_cast<size_t>(which)], nullptr);
}

bool Vm::call(const char* name, const int32_t* args, const uint32_t argc, int32_t* result) {
  if (!runtime_) return false;
  IM3Function function = nullptr;
  const M3Result status = m3_FindFunction(&function, asRuntime(runtime_), name);
  if (status) return fail(status);
  return invoke(function, args, argc, result);
}

void Vm::setClock(const ClockFn clock) { gClock = clock; }

uint32_t Vm::memorySize() const { return runtime_ ? tta_m3_MemoryLength(asRuntime(runtime_)) : 0; }

void Vm::reset() {
  if (runtime_) m3_FreeRuntime(asRuntime(runtime_));  // also frees the loaded module
  if (environment_) m3_FreeEnvironment(static_cast<IM3Environment>(environment_));
  runtime_ = nullptr;
  environment_ = nullptr;
  std::fill(std::begin(exports_), std::end(exports_), nullptr);
  code_.reset();
}

}  // namespace tta
