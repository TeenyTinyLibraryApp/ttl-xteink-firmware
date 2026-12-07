// Test-only module for test/tta_vm: memory clamp, host imports and traps.
#include "../sdk/ttl.h"

TTL_EXPORT(poke) int32_t poke(int32_t addr, int32_t value) {
  *(volatile int32_t*)(uintptr_t)addr = value;
  return *(volatile int32_t*)(uintptr_t)addr;
}
TTL_EXPORT(say) int32_t say(void) { return ttl_log(TTL_STR("hi")); }
TTL_EXPORT(spin) int32_t spin(int32_t n) {
  int32_t acc = 0;
  for (int32_t i = 0; i < n; ++i) acc += i;
  return acc;
}
TTL_EXPORT(boom) void boom(void) { __builtin_trap(); }
// Endless loop with no calls: only the watchdog (loop back-edge yield) can stop it.
TTL_EXPORT(hang) int32_t hang(int32_t n) {
  volatile int32_t i = 0;
  while (n) ++i;
  return i;
}
TTL_EXPORT(insize) int32_t insize(void) { return ttl_in_size(TTL_STR("data.txt")); }
TTL_EXPORT(inread) int32_t inread(int32_t offset) {
  char buf[4];
  return ttl_in_read(TTL_STR("data.txt"), offset, buf, (int32_t)sizeof(buf));
}
