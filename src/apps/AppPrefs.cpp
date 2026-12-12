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
    pref.pin = static_cast<uint8_t>(fieldNumber(line, kMaxPins));
    pref.sync = nextField(line) != "0";
    pref.badge = static_cast<uint8_t>(fieldNumber(line, 99));
    pref.badgeDay = static_cast<uint16_t>(fieldNumber(line, UINT16_MAX));
    pref.removed = nextField(line) == "1";
    pref.widget = nextField(line) != "0";
    if (pref.removed) pref.pin = 0;
    // A second app on the same pin slot loses it.
    if (pref.pin != 0 &&
        std::any_of(prefs.begin(), prefs.end(), [&pref](const AppPref& p) { return p.pin == pref.pin; }))
      pref.pin = 0;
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
  return !out.title.empty() && tta::isSafeFileName(out.doc);
}

std::string formatPrefs(const AppPrefs& prefs) {
  std::string text(kHeader);
  text += '\n';
  for (const AppPref& pref : prefs) {
    text.append(pref.id).append("\t").append(std::to_string(pref.pin));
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

bool setPinned(AppPrefs& prefs, const std::string_view id, const bool pinned) {
  const AppPref* found = findPref(prefs, id);
  const uint8_t old = found ? found->pin : 0;
  if (pinned == (old != 0)) return true;
  if (!pinned) {
    for (AppPref& pref : prefs) {
      if (pref.pin > old) --pref.pin;
    }
    findMutable(prefs, id)->pin = 0;
    return true;
  }
  const auto pins = static_cast<uint8_t>(
      std::count_if(prefs.begin(), prefs.end(), [](const AppPref& pref) { return pref.pin != 0; }));
  AppPref* pref = pins < kMaxPins ? prefOf(prefs, id) : nullptr;
  if (!pref) return false;
  pref->pin = static_cast<uint8_t>(pins + 1);
  pref->removed = false;
  return true;
}

std::vector<std::string> pinnedIds(const AppPrefs& prefs) {
  std::vector<std::string> ids;
  for (uint8_t pin = 1; pin <= kMaxPins; ++pin) {
    const auto it = std::find_if(prefs.begin(), prefs.end(), [pin](const AppPref& pref) { return pref.pin == pin; });
    if (it != prefs.end()) ids.emplace_back(it->id);
  }
  return ids;
}

std::vector<size_t> dockOrder(const AppPrefs& prefs, const std::vector<std::string_view>& installed, const size_t max) {
  std::vector<size_t> order;
  const auto add = [&order, max](const size_t index) {
    if (order.size() < max && std::find(order.begin(), order.end(), index) == order.end()) order.push_back(index);
  };
  for (const std::string& id : pinnedIds(prefs)) {
    const auto it = std::find(installed.begin(), installed.end(), std::string_view(id));
    if (it != installed.end()) add(static_cast<size_t>(it - installed.begin()));
  }
  for (size_t i = 0; i < installed.size(); ++i) add(i);
  return order;
}

void forgetApp(AppPrefs& prefs, const std::string_view id, const bool markRemoved) {
  setPinned(prefs, id, false);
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

}  // namespace apps
