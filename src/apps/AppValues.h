#pragma once

#include <cstdint>

// Generic per-app persistent values for built-in apps: one JSON object in /.crosspoint/apps.json,
// one key per value (use the app's name as the key). Nothing stays in RAM between calls; call from the
// main loop only (the file is read-modify-written without a lock).
namespace apps {

uint32_t loadValue(const char* key, uint32_t fallback);
bool saveValue(const char* key, uint32_t value);

}  // namespace apps
