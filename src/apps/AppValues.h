#pragma once

#include <cstdint>

// Generic per-app persistent values: one JSON object per file, one key per value. Built-in apps use
// /.crosspoint/apps.json (key = app name); Teeny Tiny Apps use their own Out/state.json. Nothing stays
// in RAM between calls; call from the main loop only (the file is read-modify-written without a lock).
namespace apps {

uint32_t loadValue(const char* path, const char* key, uint32_t fallback);
bool saveValue(const char* path, const char* key, uint32_t value);

uint32_t loadValue(const char* key, uint32_t fallback);
bool saveValue(const char* key, uint32_t value);

}  // namespace apps
