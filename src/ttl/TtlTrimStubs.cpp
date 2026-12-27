// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

// TTL 0.20.0 trim: empty stand-ins for the compiled-out CrossPoint features (OPDS stores, SD plugins,
// clippings, dictionary registry) so the kept code paths (reader, file browser, web file transfer) link
// without carrying those features. Each stub answers "nothing there".

#include <ArduinoJson.h>

#include <vector>

#include "ClippingStore.h"
#include "OpdsServerStore.h"
#include "OpdsTokenStore.h"
#include "util/DictZip.h"
#include "util/DictionaryRegistry.h"
#include "util/PluginEvents.h"
#include "util/PluginHttp.h"
#include "util/PluginLocations.h"

// --- OPDS stores: never loaded, always empty ---
// cppcheck-suppress functionStatic
void OpdsServerStore::toJson(JsonDocument& doc) const { doc.to<JsonArray>(); }
// cppcheck-suppress functionStatic
bool OpdsServerStore::fromJson(JsonVariantConst) { return true; }
// cppcheck-suppress functionStatic
bool OpdsServerStore::addServer(const OpdsServer&) { return false; }
// cppcheck-suppress functionStatic
bool OpdsServerStore::updateServer(size_t, const OpdsServer&) { return false; }
// cppcheck-suppress functionStatic
bool OpdsServerStore::removeServer(size_t) { return false; }
// cppcheck-suppress functionStatic
const OpdsServer* OpdsServerStore::getServer(size_t) const { return nullptr; }

// cppcheck-suppress functionStatic
void OpdsTokenStore::toJson(JsonDocument& doc) const { doc.to<JsonArray>(); }
// cppcheck-suppress functionStatic
bool OpdsTokenStore::fromJson(JsonVariantConst) { return true; }

// --- SD plugins: none installed, no subscribers ---
namespace PluginLocations {
std::vector<Entry> scanPlugins() { return {}; }
bool anyPluginInstalledOnDisk() { return false; }
std::string findPluginDir(const char*) { return {}; }
}  // namespace PluginLocations

namespace pluginevents {
void refreshSubscriptions() {}
bool anySubscriber(Event) { return false; }
bool wantsConnectAny() { return false; }
void emit(Event, const Var*, size_t) {}
void drain(GfxRenderer*, size_t, DrainLimits) {}
}  // namespace pluginevents

namespace pluginhttp {
void readHeaders(JsonVariantConst, Headers&) {}
int requestStream(freeink::SecureHttpClient*, const std::string&, const std::string&, const std::string&,
                  const Headers&, const StreamStart&, const StreamData&, bool& complete, const std::function<bool()>&) {
  complete = false;
  return -1;
}
}  // namespace pluginhttp

// --- Clippings: no book ever has clippings; moving or deleting a book still succeeds ---
ClippingStore ClippingStore::instance;

// cppcheck-suppress functionStatic
bool ClippingStore::loadForBook(const std::string&, const std::string&, const std::string&, const std::string&) {
  clippingSize = 0;
  return true;
}
// cppcheck-suppress functionStatic
void ClippingStore::unload() { clippingSize = 0; }
// cppcheck-suppress functionStatic
ClippingStore::AddResult ClippingStore::addClipping(uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t,
                                                    uint16_t, const char*, uint16_t, const std::string&, uint32_t,
                                                    uint32_t, uint32_t) {
  return AddResult::SaveFailed;
}
// cppcheck-suppress functionStatic
bool ClippingStore::removeClippingAt(size_t) { return false; }
// cppcheck-suppress functionStatic
const Clipping* ClippingStore::clippingAt(size_t) const { return nullptr; }
// cppcheck-suppress functionStatic
bool ClippingStore::deleteForFilePath(const std::string&, const std::string&) { return true; }
// cppcheck-suppress functionStatic
bool ClippingStore::moveBook(const std::string&, const std::string&) { return true; }

// --- Dictionaries: none discovered ---
namespace DictionaryRegistry {
// cppcheck-suppress functionStatic
void discover(std::vector<DictionaryEntry>& out) { out.clear(); }
}  // namespace DictionaryRegistry

// Simulator links every object, including the kept clipping-selection and dictionary lookup code that book
// descriptions share. On device those objects are dropped when unused; these stand-ins satisfy the simulator.
namespace DictionaryRegistry {
// cppcheck-suppress functionStatic
bool resolveBasePath(const char*, std::string& basePathOut) {
  basePathOut.clear();
  return false;
}
}  // namespace DictionaryRegistry

namespace DictZip {
// cppcheck-suppress functionStatic
bool extractEntry(const char*, uint32_t, uint32_t, HalFile&, ExtractError* outError) {
  if (outError) *outError = ExtractError::ReadError;
  return false;
}
}  // namespace DictZip
