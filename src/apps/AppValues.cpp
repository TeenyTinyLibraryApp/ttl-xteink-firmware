#include "apps/AppValues.h"

#include <ArduinoJson.h>
#include <PersistableStore.h>

namespace apps {
namespace {

constexpr const char* kPath = "/.crosspoint/apps.json";

}  // namespace

uint32_t loadValue(const char* key, const uint32_t fallback) {
  JsonDocument doc;
  if (!PersistableStoreBase::readDocFromFile(kPath, doc)) return fallback;
  return doc[key] | fallback;
}

bool saveValue(const char* key, const uint32_t value) {
  JsonDocument doc;
  PersistableStoreBase::readDocFromFile(kPath, doc);  // a missing or bad file starts a fresh object
  doc[key] = value;
  return PersistableStoreBase::writeDocToFile(kPath, doc);
}

}  // namespace apps
