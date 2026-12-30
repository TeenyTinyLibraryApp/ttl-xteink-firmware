// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "ttl/TtlScriptFont.h"

#include <Epub.h>
#include <Epub/BookMetadataCache.h>
#include <HalStorage.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <Print.h>
#include <ZipFile.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "fontIds.h"
#include "tta/TtaLimits.h"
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

bool ttlRestoreTamilUiFont(GfxRenderer& renderer, const bool retry) {
  if (!ttlApplyScriptFont(renderer, "ta", "")) return false;
  if (retry) sdFontSystem.ensureLoaded(renderer, /*retryUnavailable=*/true);
  // A UI font with no Tamil glyphs (no fallback loaded) measures Tamil text as nothing.
  return renderer.getTextWidth(UI_10_FONT_ID, "\xE0\xAE\xA4\xE0\xAE\xAE") > 0;  // "தம"
}

int ttlTamilReaderFontId() {
  if (ttlPickScriptFontFamily({SETTINGS.readerFontFamilyName()}, "ta", "").empty()) return 0;
  return SETTINGS.getReaderFontId();
}

bool ttlEnsureUiScriptFonts(GfxRenderer& renderer) { return sdFontSystem.ensureTamilUiFallback(renderer); }

namespace {

class CapturePrint final : public Print {
 public:
  std::string text;
  size_t write(uint8_t c) override {
    if (text.size() < 8192) text.push_back(static_cast<char>(c));
    return 1;
  }
  size_t write(const uint8_t* buffer, size_t size) override {
    const size_t room = text.size() < 8192 ? 8192 - text.size() : 0;
    if (room) text.append(reinterpret_cast<const char*>(buffer), std::min(room, size));
    return size;
  }
};

std::string xmlAttr(const std::string& xml, const char* key) {
  const size_t at = xml.find(key);
  if (at == std::string::npos) return "";
  size_t q = xml.find('"', at);
  if (q == std::string::npos) return "";
  const size_t end = xml.find('"', q + 1);
  if (end == std::string::npos) return "";
  return xml.substr(q + 1, end - q - 1);
}

std::string opfLanguage(const std::string& path) {
  ZipFile zip(path);
  if (!zip.open()) return "";
  CapturePrint container;
  zip.readFileToStream("META-INF/container.xml", container, 512);
  std::string opf = xmlAttr(container.text, "full-path");
  if (opf.empty()) opf = "content.opf";
  CapturePrint pkg;
  zip.readFileToStream(opf.c_str(), pkg, 512);
  zip.close();
  const size_t tag = pkg.text.find("language");
  if (tag == std::string::npos) return "";
  const size_t gt = pkg.text.find('>', tag);
  if (gt == std::string::npos) return "";
  const size_t lt = pkg.text.find('<', gt + 1);
  if (lt == std::string::npos) return "";
  std::string lang = pkg.text.substr(gt + 1, lt - gt - 1);
  while (!lang.empty() && (lang.front() == ' ' || lang.front() == '\n' || lang.front() == '\r'))
    lang.erase(lang.begin());
  while (!lang.empty() && (lang.back() == ' ' || lang.back() == '\n' || lang.back() == '\r')) lang.pop_back();
  return lang;
}

bool bookLangTamil(const std::string& path) {
  if (path.empty()) return false;
  const std::string cachePath = std::string("/.crosspoint/epub_") + std::to_string(std::hash<std::string>{}(path));
  BookMetadataCache cache(cachePath);
  if (cache.load()) return ttlNeedsTamilFont(cache.coreMetadata.language, "");
  return ttlNeedsTamilFont(opfLanguage(path), "");
}

bool bookNeedsTamil(const std::string& path, const std::string& title, const std::string& author) {
  if (ttlNeedsTamilFont("", title) || ttlNeedsTamilFont("", author)) return true;
  return bookLangTamil(path);
}

bool recentBooksNeedTamil() {
  const auto& books = RECENT_BOOKS.getBooks();
  return std::any_of(books.begin(), books.end(),
                     [](const RecentBook& book) { return bookNeedsTamil(book.path, book.title, book.author); });
}

bool libraryNeedsTamil() {
  library::LibraryIndexFile index;
  if (!index.open(library::libraryIndexPath())) return recentBooksNeedTamil();
  const uint16_t count = index.bookCount();
  for (uint16_t i = 0; i < count; ++i) {
    library::ClixRecord record;
    if (!index.readRecord(i, record)) continue;
    std::string title;
    std::string author;
    if (!index.readTitle(record, title) || title.empty()) index.readName(record, title);
    index.readAuthor(record, author);
    if (ttlNeedsTamilFont("", title) || ttlNeedsTamilFont("", author)) return true;
    std::string path;
    if (index.readPath(record, path) && bookLangTamil(path)) return true;
  }
  return false;
}

bool indexFileNeedsTamil(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("TTL", path, file)) return false;
  std::string line;
  line.reserve(256);
  bool found = false;
  while (file.available() > 0) {
    const int c = file.read();
    if (c < 0) break;
    if (c != '\n') {
      if (line.size() < 512) line.push_back(static_cast<char>(c));
      continue;
    }
    ttl::TtlDocIndexEntry entry;
    if (ttlParseDocIndexLine(line.c_str(), entry) &&
        (ttlNeedsTamilFont(entry.lang, entry.title) || ttlHasTamilScript(entry.source))) {
      found = true;
      break;
    }
    line.clear();
  }
  if (!found && !line.empty()) {
    ttl::TtlDocIndexEntry entry;
    if (ttlParseDocIndexLine(line.c_str(), entry) &&
        (ttlNeedsTamilFont(entry.lang, entry.title) || ttlHasTamilScript(entry.source))) {
      found = true;
    }
  }
  file.close();
  return found;
}

bool appsNeedTamil() {
  static constexpr const char* kApps[] = {"news", "blogs", "magazine"};
  return std::any_of(std::begin(kApps), std::end(kApps),
                     [](const char* id) { return indexFileNeedsTamil(tta::appPath(id, "Out", "_index.tsv")); });
}

bool startsWith(const char* name, const char* prefix) {
  return name && std::strncmp(name, prefix, std::strlen(prefix)) == 0;
}

// 1 needs Tamil, 0 does not, -1 keep current state.
int screenTamilNeed(const char* name, const int activityNeed) {
  if (activityNeed >= 0) return activityNeed;
  if (!name) return -1;
  if (std::strcmp(name, "Home") == 0) return recentBooksNeedTamil() ? 1 : 0;
  if (std::strcmp(name, "Library") == 0) return libraryNeedsTamil() ? 1 : 0;
  if (std::strcmp(name, "TtaApp") == 0) return appsNeedTamil() ? 1 : 0;
  if (startsWith(name, "EpubReader") || startsWith(name, "XtcReader")) {
    const std::string& path = APP_STATE.openEpubPath;
    if (path.empty()) return -1;
    std::string title;
    std::string author;
    Epub epub(path, "/.crosspoint");
    epub.loadMetadata(title, author);
    return bookNeedsTamil(path, title, author) ? 1 : 0;
  }
  if (std::strcmp(name, "Confirmation") == 0 || std::strcmp(name, "Details") == 0) return -1;
  // Settings, TTL pages, and other English UI screens do not keep the Tamil faces.
  return 0;
}

}  // namespace

// Set when the text hook loaded the fallback on a screen the screen-level check calls English-only;
// cleared when the screen changes, so that screen keeps the faces for its later redraws.
bool hookLoaded = false;
char hookActivity[40] = {};
bool hookActivitySet = false;

void ttlSyncUiScriptFonts(GfxRenderer& renderer, const char* activityName, const int activityNeed) {
  // Copy the name: the previous activity (and its name string) may already be destroyed.
  const char* name = activityName ? activityName : "";
  if (!hookActivitySet || std::strncmp(name, hookActivity, sizeof(hookActivity) - 1) != 0) {
    hookLoaded = false;
    hookActivitySet = true;
    std::strncpy(hookActivity, name, sizeof(hookActivity) - 1);
    hookActivity[sizeof(hookActivity) - 1] = '\0';
  }
  const int need = screenTamilNeed(activityName, activityNeed);
  if (need > 0) {
    sdFontSystem.ensureTamilUiFallback(renderer);
  } else if (need == 0 && !hookLoaded) {
    sdFontSystem.releaseTamilUiFallback(renderer);
  }
}

void ttlTamilTextHook(GfxRenderer& renderer, const char* text) {
  static bool loading = false;
  if (loading) return;
  // Tamil is U+0B80..U+0BFF = E0 AE 80 .. E0 AF BF. ASCII-only strings stop at the first byte.
  bool tamil = false;
  for (const auto* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
    if (*p == 0xE0 && (p[1] == 0xAE || p[1] == 0xAF)) {
      tamil = true;
      break;
    }
  }
  if (!tamil) return;
  loading = true;
  hookLoaded = true;
  sdFontSystem.ensureTamilUiFallback(renderer);
  loading = false;
}

}  // namespace ttl
