// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

// Teeny Tiny Apps runner adapter. The only code that knows the WebAssembly engine (wasm3 today,
// WAMR as the fallback) is TtaVm.cpp. The app contract is the "ttl" import module: every import
// takes and returns i32 and strings are (ptr, len) in app memory, so a browser simulator can
// implement the same imports in JS. No Arduino or renderer dependency: host-tested in test/tta_vm.
namespace tta {

inline constexpr size_t kMaxImportArgs = 5;

// One host-import call. `trap` stops the app (bad pointer, misuse).
struct HostCall {
  void* user;
  uint8_t* memory;
  uint32_t memorySize;
  bool trap = false;

  // [ptr, ptr + len) inside app memory, or nullptr (and trap) when out of range.
  uint8_t* bytes(int32_t ptr, int32_t len);
  const char* span(const int32_t ptr, const int32_t len) { return reinterpret_cast<const char*>(bytes(ptr, len)); }
};

using HostFn = int32_t (*)(HostCall& call, const int32_t* args);

struct HostImport {
  const char* name;       // import name in module "ttl"
  const char* signature;  // wasm3 form, all i32: "i()", "i(ii)", ...
  uint8_t argc;           // number of i32 arguments (<= kMaxImportArgs)
  HostFn fn;
  uint16_t permission;  // bit the app must be granted; 0 = always linked
};

using ClockFn = uint32_t (*)();

// Optional app exports; a missing one is skipped.
enum class Export : uint8_t { Init, Button, Draw, Exit, Count };

struct VmLimits {
  uint32_t linearBytes;       // real bytes backing the app's 64 KB wasm page
  uint32_t stackBytes;        // runner value stack
  uint32_t callBudgetMs = 0;  // watchdog per export call (needs setClock); 0 = off
};

class Vm {
 public:
  Vm() = default;
  ~Vm() { reset(); }
  Vm(const Vm&) = delete;
  Vm& operator=(const Vm&) = delete;

  // Takes the module bytes (the runner reads them lazily, so they live as long as the VM). Imports
  // whose permission is not in `granted` are left unlinked: the app traps if it calls one.
  bool load(std::unique_ptr<uint8_t[]> code, uint32_t size, const VmLimits& limits, const HostImport* imports,
            size_t importCount, uint16_t granted, void* user);
  bool call(Export which, int32_t a = 0, int32_t b = 0);
  bool call(const char* name, const int32_t* args, uint32_t argc, int32_t* result = nullptr);
  void reset();

  bool loaded() const { return runtime_ != nullptr; }
  const char* error() const { return error_; }
  uint32_t memorySize() const;
  // Watchdog for the export calls that follow (tta_init gets a longer one than buttons and draws).
  void setCallBudget(uint32_t ms) { callBudgetMs_ = ms; }
  // Millisecond clock for the call watchdog (millis() on the device). One VM runs at a time.
  static void setClock(ClockFn clock);

 private:
  bool fail(const char* error);
  bool invoke(void* function, const int32_t* args, uint32_t argc, int32_t* result);

  std::unique_ptr<uint8_t[]> code_;
  void* environment_ = nullptr;
  void* runtime_ = nullptr;
  void* exports_[static_cast<size_t>(Export::Count)] = {};
  const char* error_ = nullptr;
  uint32_t callBudgetMs_ = 0;
};

}  // namespace tta
