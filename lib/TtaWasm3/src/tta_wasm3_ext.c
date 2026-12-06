// TTL addition (not part of upstream wasm3). See tta_wasm3_ext.h.
#include "tta_wasm3_ext.h"

#include "m3_env.h"

void tta_m3_SetMemoryLimit(IM3Runtime runtime, uint32_t bytes) { runtime->memoryLimit = bytes; }

uint32_t tta_m3_MemoryLength(IM3Runtime runtime) {
  return runtime->memory.mallocated ? (uint32_t)runtime->memory.mallocated->length : 0;
}
