// TTL addition (not part of upstream wasm3): accessors for runtime fields that wasm3.h does not
// expose. Compiled inside this library so struct layouts always match the library's build flags.
#pragma once

#include "wasm3.h"

#ifdef __cplusplus
extern "C" {
#endif

// Caps the real bytes backing linear memory (a 64 KB wasm page is backed by `bytes` only).
// Call before m3_LoadModule.
void tta_m3_SetMemoryLimit(IM3Runtime runtime, uint32_t bytes);
// Current backed linear-memory length in bytes (0 when the module has no memory).
uint32_t tta_m3_MemoryLength(IM3Runtime runtime);

#ifdef __cplusplus
}
#endif
