// TTL-SIM: host stubs for TTL firmware symbols whose device source is
// excluded from the simulator build (FirmwareFlasher.cpp writes flash).
#include <cstdint>

namespace firmware_flash {
// 0x0005 = ESP32-C3 image chip id, so OTA checks behave as on an X4.
uint16_t runningPartitionChipId() { return 0x0005; }
}  // namespace firmware_flash

#ifdef __EMSCRIPTEN__
#include <sys/time.h>
// The browser owns the clock; TrustedTime's "set system time" is a no-op here.
extern "C" int settimeofday(const struct timeval*, const struct timezone*) { return 0; }
#endif
