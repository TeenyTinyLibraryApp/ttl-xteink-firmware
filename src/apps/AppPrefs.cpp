// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Teeny Tiny Library contributors

#include "apps/AppPrefs.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "tta/TtaLimits.h"

namespace apps {
namespace {

// The text without a UTF-8 letter cut off at its end.
std::string_view dropCutLetter(std::string_view text) {
  size_t start = text.size();
  size_t tail = 0;  // continuation bytes at the end
  while (start > 0 && tail < 3 && (static_cast<unsigned char>(text[start - 1]) & 0xC0) == 0x80) {
    --start;
    ++tail;
  }
  if (start == 0) return text;
  const auto lead = static_cast<unsigned char>(text[start - 1]);
  const size_t need = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
  return tail < need ? text.substr(0, start - 1) : text;
}

constexpr std::string_view kHeader = "#ttl-apps-v1";

// Next tab-separated field of `line` (advances it); missing fields read as "".
std::string_view nextField(std::string_view& line) {
  const size_t tab = line.find('\t');
  const std::string_view field = line.substr(0, tab);
  line = tab == std::string_view::npos ? std::string_view() : line.substr(tab + 1);
  return field;
}

uint32_t fieldNumber(std::string_view& line, const uint32_t max) {
  const std::string_view field = nextField(line);
  uint32_t value = 0;
  for (const char c : field) {
    if (c < '0' || c > '9') return 0;
    value = std::min<uint32_t>(value * 10 + static_cast<uint32_t>(c - '0'), max + 1);
  }
  return value > max ? 0 : value;
}

AppPref* findMutable(AppPrefs& prefs, const std::string_view id) {
  const auto it = std::find_if(prefs.begin(), prefs.end(), [id](const AppPref& pref) { return id == pref.id; });
  return it == prefs.end() ? nullptr : &*it;
}

}  // namespace

AppPrefs parsePrefs(std::string_view text) {
  AppPrefs prefs;
  bool header = false;
  while (!text.empty() && prefs.size() < kMaxPrefs) {
    const size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (!header) {
      if (line != kHeader) return {};  // unknown format: defaults
      header = true;
      continue;
    }
    const std::string_view id = nextField(line);
    if (!tta::isSafeAppId(id) || id.size() >= sizeof(AppPref::id) || findPref(prefs, id)) continue;
    AppPref pref;
    std::memcpy(pref.id, id.data(), id.size());
    nextField(line);  // the retired Home pin column
    pref.sync = nextField(line) != "0";
    pref.badge = static_cast<uint8_t>(fieldNumber(line, 99));
    pref.badgeDay = static_cast<uint16_t>(fieldNumber(line, UINT16_MAX));
    pref.removed = nextField(line) == "1";
    pref.widget = nextField(line) != "0";
    prefs.push_back(pref);
  }
  return prefs;
}

bool parseWidgetLine(std::string_view text, WidgetLine& out) {
  text = text.substr(0, text.find('\n'));
  if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
  out.doc = nextField(text);
  const std::string_view second = nextField(text);
  // "<doc>\t<title>" (old) or "<doc>\t<source>\t<title>": a field left after the second one.
  const bool threeFields = !text.empty();
  out.source = threeFields ? second : std::string_view();
  out.title = dropCutLetter(threeFields ? nextField(text) : second);
  const uint32_t progress = threeFields ? fieldNumber(text, 100) : 0;
  out.progress = static_cast<uint8_t>(progress < 100 ? progress : 0);  // a finished article is no longer part-read
  return !out.title.empty() && tta::isSafeFileName(out.doc);
}

std::string formatPrefs(const AppPrefs& prefs) {
  std::string text(kHeader);
  text += '\n';
  for (const AppPref& pref : prefs) {
    text.append(pref.id).append("\t0");  // the retired pin column
    text.append(pref.sync ? "\t1\t" : "\t0\t").append(std::to_string(pref.badge));
    text.append("\t")
        .append(std::to_string(pref.badgeDay))
        .append(pref.removed ? "\t1" : "\t0")
        .append(pref.widget ? "\t1\n" : "\t0\n");
  }
  return text;
}

const AppPref* findPref(const AppPrefs& prefs, const std::string_view id) {
  const auto it = std::find_if(prefs.begin(), prefs.end(), [id](const AppPref& pref) { return id == pref.id; });
  return it == prefs.end() ? nullptr : &*it;
}

AppPref* prefOf(AppPrefs& prefs, const std::string_view id) {
  if (AppPref* pref = findMutable(prefs, id)) return pref;
  if (!tta::isSafeAppId(id) || id.size() >= sizeof(AppPref::id) || prefs.size() >= kMaxPrefs) return nullptr;
  AppPref pref;
  std::memcpy(pref.id, id.data(), id.size());
  prefs.push_back(pref);
  return &prefs.back();
}

uint8_t shownBadge(const AppPref& pref, const int32_t today) {
  return pref.badgeDay == 0 || pref.badgeDay == today ? pref.badge : 0;
}

bool setBadge(AppPrefs& prefs, const std::string_view id, const int32_t value, const bool persistent,
              const int32_t today) {
  AppPref* pref = prefOf(prefs, id);
  if (!pref) return false;
  const auto badge = static_cast<uint8_t>(std::clamp<int32_t>(value, 0, 99));
  // Day-scoped with an unknown clock: there is no day to show it on.
  const auto day = static_cast<uint16_t>(persistent ? 0 : std::clamp<int32_t>(today, 0, UINT16_MAX));
  if (!persistent && day == 0) return false;
  if (pref->badge == badge && pref->badgeDay == day) return false;
  pref->badge = badge;
  pref->badgeDay = day;
  return true;
}

void forgetApp(AppPrefs& prefs, const std::string_view id, const bool markRemoved) {
  if (markRemoved) {
    if (AppPref* pref = prefOf(prefs, id)) {
      pref->removed = true;
      pref->badge = 0;
      pref->badgeDay = 0;
    }
    return;
  }
  prefs.erase(std::remove_if(prefs.begin(), prefs.end(), [id](const AppPref& pref) { return id == pref.id; }),
              prefs.end());
}

std::vector<std::string> oneSyncFetchApps(const std::vector<FetchAppCandidate>& installed, const AppPrefs& prefs) {
  std::vector<std::string> out;
  for (const FetchAppCandidate& app : installed) {
    if (!app.canFetch || app.id.empty()) continue;
    const AppPref* pref = findPref(prefs, app.id);
    if (pref && (pref->removed || !pref->sync)) continue;
    out.push_back(app.id);
  }
  return out;
}

}  // namespace apps
