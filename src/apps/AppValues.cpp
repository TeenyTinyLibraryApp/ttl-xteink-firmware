#include "apps/AppValues.h"

#include <ArduinoJson.h>
#include <PersistableStore.h>

namespace apps {
namespace {

constexpr const char* kBuiltinPath = "/.crosspoint/apps.json";

}  // namespace

uint32_t loadValue(const char* path, const char* key, const uint32_t fallback) {
  JsonDocument doc;
  if (!PersistableStoreBase::readDocFromFile(path, doc)) return fallback;
  return doc[key] | fallback;
}

bool saveValue(const char* path, const char* key, const uint32_t value) {
  JsonDocument doc;
  PersistableStoreBase::readDocFromFile(path, doc);  // a missing or bad file starts a fresh object
  doc[key] = value;
  return PersistableStoreBase::writeDocToFile(path, doc);
}

uint32_t loadValue(const char* key, const uint32_t fallback) { return loadValue(kBuiltinPath, key, fallback); }

bool saveValue(const char* key, const uint32_t value) { return saveValue(kBuiltinPath, key, value); }

}  // namespace apps
