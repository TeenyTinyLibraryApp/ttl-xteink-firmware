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

inline constexpr size_t kMaxImportArgs = 4;

// One host-import call. `trap` stops the app (bad pointer, misuse).
struct HostCall {
  void* user;
  uint8_t* memory;
  uint32_t memorySize;
  bool trap = false;

  // [ptr, ptr + len) inside app memory, or nullptr (and trap) when out of range.
  const char* span(int32_t ptr, int32_t len);
};

using HostFn = int32_t (*)(HostCall& call, const int32_t* args);

struct HostImport {
  const char* name;       // import name in module "ttl"
  const char* signature;  // wasm3 form, all i32: "i()", "i(ii)", ...
  uint8_t argc;           // number of i32 arguments (<= kMaxImportArgs)
  HostFn fn;
};

// Optional app exports; a missing one is skipped.
enum class Export : uint8_t { Init, Button, Draw, Exit, Count };

struct VmLimits {
  uint32_t linearBytes;  // real bytes backing the app's 64 KB wasm page
  uint32_t stackBytes;   // runner value stack
};

class Vm {
 public:
  Vm() = default;
  ~Vm() { reset(); }
  Vm(const Vm&) = delete;
  Vm& operator=(const Vm&) = delete;

  // Takes the module bytes (the runner reads them lazily, so they live as long as the VM).
  bool load(std::unique_ptr<uint8_t[]> code, uint32_t size, const VmLimits& limits, const HostImport* imports,
            size_t importCount, void* user);
  bool call(Export which, int32_t a = 0, int32_t b = 0);
  bool call(const char* name, const int32_t* args, uint32_t argc, int32_t* result = nullptr);
  void reset();

  bool loaded() const { return runtime_ != nullptr; }
  const char* error() const { return error_; }
  uint32_t memorySize() const;

 private:
  bool fail(const char* error);
  bool invoke(void* function, const int32_t* args, uint32_t argc, int32_t* result);

  std::unique_ptr<uint8_t[]> code_;
  void* environment_ = nullptr;
  void* runtime_ = nullptr;
  void* exports_[static_cast<size_t>(Export::Count)] = {};
  const char* error_ = nullptr;
};

}  // namespace tta
