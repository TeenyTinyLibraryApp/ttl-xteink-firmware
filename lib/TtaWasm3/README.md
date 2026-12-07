# TtaWasm3

Vendored [wasm3](https://github.com/wasm3/wasm3) **v0.9.0** for Teeny Tiny Apps (TTA). Third-party code, kept out of the
CrossPoint `lib/` modules and out of cppcheck/clang-format. Only `src/tta/TtaVm.cpp` includes it, so the runner can be
swapped (WAMR fallback) by replacing that one file and this folder.

- Source: `https://github.com/wasm3/wasm3/archive/refs/tags/v0.9.0.tar.gz`, sha256 `cab79ce74bcac25bbf80b5ebe14af9795b9bac30b05ee8f620a3bc8002f3b8e6`
- Copied (unchanged except the TTL patch below): `source/m3_*.{c,h}` core, `wasm3.h`, `wasm3_defs.h`, `LICENSE` (MIT).
- Left out: WASI/uvwasi/libc/tracer bindings, extensions, platforms, tests.
- Build flags (`library.json`): interpreter stays in flash (`M3_IN_IRAM` drops the per-op `IRAM_ATTR`, saving shared C3 IRAM/DRAM);
  no float ops (`d_m3HasFloat=0`, float modules fail only if they execute a float op); native stack per call bounded to 3 KB;
  short error strings.
- TTL patch (the only edit to upstream files): `src/m3_exec.h` `ContinueLoop` / `ContinueLoopIf` call `m3_Yield()` on each loop
  back-edge (marked `TTL patch`), so the call watchdog also stops tight loops that make no calls. Upstream already calls
  `m3_Yield()` on every function call.
- TTL addition: `src/tta_wasm3_ext.{h,c}` sets the linear-memory clamp (`M3Runtime::memoryLimit`) and reads the backed length.
  It is compiled inside this library so the internal struct layout always matches these build flags; `src/tta/TtaVm.cpp`
  includes only `wasm3.h` and this header. A 64 KB wasm page is backed by the manifest size only. It also defines the strong
  `m3_Yield` (call watchdog: clock read every 1024 yields, trap past the per-call deadline).
