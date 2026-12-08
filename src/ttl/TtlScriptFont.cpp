// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlScriptFont.h"

#include <Logging.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

#include "CrossPointSettings.h"
#include "SdCardFontSystem.h"
#include "ttl/TtlSyncCore.h"
#include "ttl/TtlSystemFiles.h"

namespace ttl {

bool ttlApplyScriptFont(GfxRenderer& renderer, const std::string& lang, const std::string& sample) {
  std::string wanted;
  const bool savedIsTamil = !ttlPickScriptFontFamily({SETTINGS.sdFontFamilyName}, "ta", "").empty();
  if (!savedIsTamil && ttlNeedsTamilFont(lang, sample)) {
    std::vector<std::string> names;
    const auto& families = sdFontSystem.registry().getFamilies();
    names.reserve(families.size());
    std::transform(families.begin(), families.end(), std::back_inserter(names),
                   [](const auto& family) { return family.name; });
    wanted = ttlPickScriptFontFamily(names, lang, sample);
    if (wanted.empty()) LOG_DBG("TTL", "No Tamil SD font installed; keeping the current font");
  }
  if (wanted.size() >= sizeof(SETTINGS.sessionFontFamilyName)) wanted.clear();
  if (wanted != SETTINGS.sessionFontFamilyName) {
    std::strncpy(SETTINGS.sessionFontFamilyName, wanted.c_str(), sizeof(SETTINGS.sessionFontFamilyName) - 1);
    SETTINGS.sessionFontFamilyName[sizeof(SETTINGS.sessionFontFamilyName) - 1] = '\0';
    LOG_INF("TTL", "Script font session: %s", wanted.empty() ? "(saved font)" : wanted.c_str());
    sdFontSystem.ensureLoaded(renderer, /*retryUnavailable=*/false);
  }
  return savedIsTamil || SETTINGS.sessionFontFamilyName[0] != '\0';
}

void ttlApplyNewsScriptFont(GfxRenderer& renderer) {
  std::vector<TtlNewsIndexEntry> entries;
  if (ttlLoadNewsIndex(entries) && ttlNewsHasTamil(entries)) ttlApplyScriptFont(renderer, "ta", "");
}

int ttlTamilReaderFontId() {
  if (ttlPickScriptFontFamily({SETTINGS.readerFontFamilyName()}, "ta", "").empty()) return 0;
  return SETTINGS.getReaderFontId();
}

}  // namespace ttl
