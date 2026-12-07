// TTL addition (not part of upstream wasm3). See tta_wasm3_ext.h.
#include "tta_wasm3_ext.h"

#include "m3_env.h"

void tta_m3_SetMemoryLimit(IM3Runtime runtime, uint32_t bytes) { runtime->memoryLimit = bytes; }

uint32_t tta_m3_MemoryLength(IM3Runtime runtime) {
  return runtime->memory.mallocated ? (uint32_t)runtime->memory.mallocated->length : 0;
}

const char* const tta_m3Err_timeout = "app took too long";

static tta_m3_clock_fn s_clock;
static uint32_t s_deadline;
static uint32_t s_countdown;

enum { kYieldsPerClockRead = 1024 };

void tta_m3_SetDeadline(tta_m3_clock_fn clock, uint32_t budgetMs) {
  s_clock = budgetMs ? clock : NULL;
  s_deadline = s_clock ? s_clock() + budgetMs : 0;
  s_countdown = kYieldsPerClockRead;
}

// Strong definition: replaces wasm3's weak no-op m3_Yield (m3_core.c).
M3Result m3_Yield(void) {
  if (!s_clock || --s_countdown) return m3Err_none;
  s_countdown = kYieldsPerClockRead;
  return (int32_t)(s_clock() - s_deadline) >= 0 ? tta_m3Err_timeout : m3Err_none;
}
