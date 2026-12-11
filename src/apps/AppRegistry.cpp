#include "apps/AppRegistry.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <numeric>
#include <string_view>
#include <vector>

#include "ttl/TtlSystemFiles.h"

#if TTA_ENABLED
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#endif

namespace apps {
namespace {

constexpr char kUpdateDot[] = " \xE2\x80\xA2";

struct IconName {
  const char* name;
  UIIcon icon;
};
// Manifest icon names the theme has art for.
constexpr IconName kIcons[] = {{"Book", Book},         {"Recent", Recent},     {"Folder", Folder}, {"Library", Library},
                               {"Bookmark", Bookmark}, {"Settings", Settings}, {"Wifi", Wifi}};

HomeRow& addRow(HomeRows& out, const RowKind kind, const HomeMenuItem item, const UIIcon icon) {
  HomeRow& row = out.rows[out.count++];
  row.kind = kind;
  row.item = item;
  row.icon = icon;
  return row;
}

#if TTA_ENABLED
void addPins(HomeRows& out, const AppPrefs& prefs) {
  const std::vector<std::string> pins = pinnedIds(prefs);
  const int32_t today = tta::engine::today();
  for (size_t i = 0; i < pins.size(); ++i) {
    tta::Manifest manifest;
    if (!tta::readManifest(pins[i], manifest)) continue;  // removed behind our back: no row
    const auto item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::PIN_1) + static_cast<int>(i));
    const bool icon = tta::readIcon(pins[i], out.icons[i]);
    if (icon) out.slots[1 + i] = out.icons[i];
    HomeRow& row = addRow(out, RowKind::App, item, icon ? iconSlot(1 + i, Blocks) : builtinIcon(manifest.icon.c_str()));
    std::strncpy(row.id, pins[i].c_str(), sizeof(row.id) - 1);
    tileLabel(row.label, sizeof(row.label), manifest.name.c_str(), shownBadge(*findPref(prefs, pins[i]), today), "");
  }
}

// Apps tile badge: the unread counts of the apps that have no tile of their own.
uint8_t unpinnedBadge(const AppPrefs& prefs) {
  const int32_t today = tta::engine::today();
  const uint32_t total = std::accumulate(prefs.begin(), prefs.end(), 0u, [today](uint32_t sum, const AppPref& pref) {
    return pref.pin == 0 && !pref.removed ? sum + shownBadge(pref, today) : sum;
  });
  return static_cast<uint8_t>(std::min<uint32_t>(total, 99));
}
#endif

}  // namespace

UIIcon builtinIcon(const char* name) {
  const auto it = std::find_if(std::begin(kIcons), std::end(kIcons),
                               [name](const IconName& entry) { return std::string_view(name) == entry.name; });
  return it == std::end(kIcons) ? Blocks : it->icon;
}

void buildHomeRows(HomeRows& out) {
  out.count = 0;
  out.slots[0] = kTtlIcon;
  HomeRow& ttl = addRow(out, RowKind::Ttl, HomeMenuItem::TTL, iconSlot(0, Wifi));
  tileLabel(ttl.label, sizeof(ttl.label), "Teeny Tiny Library", 0, ttl::ttlHasPendingUpdate('F') ? kUpdateDot : "");
#if TTA_ENABLED
  const AppPrefs prefs = loadPrefs();
  addPins(out, prefs);
  HomeRow& all = addRow(out, RowKind::Apps, HomeMenuItem::TTA_APPS, Blocks);
  tileLabel(all.label, sizeof(all.label), "Apps", unpinnedBadge(prefs),
            ttl::ttlHasPendingUpdate('A') ? kUpdateDot : "");
#endif
}

const HomeRow* findRow(const HomeRows& rows, const HomeMenuItem item) {
  for (uint8_t i = 0; i < rows.count; ++i) {
    if (rows.rows[i].item == item) return &rows.rows[i];
  }
  return nullptr;
}

void openRow(const HomeRow& row, ActivityManager& manager) {
  switch (row.kind) {
    case RowKind::Ttl:
      manager.goToTtlSync();
      break;
#if TTA_ENABLED
    case RowKind::App:
      manager.goToInstalledApp(row.id);
      break;
    case RowKind::Apps:
      manager.goToTtaApps();
      break;
#else
    default:
      break;
#endif
  }
}

bool homeItemOfApp(const std::string& appId, HomeMenuItem& item) {
  const std::vector<std::string> pins = pinnedIds(loadPrefs());
  const auto it = std::find(pins.begin(), pins.end(), appId);
  if (it == pins.end()) return false;
  item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::PIN_1) + static_cast<int>(it - pins.begin()));
  return true;
}

HomeMenuItem homeItemOfActivity(const std::string& activityName) {
  if (activityName == "TtlSync") return HomeMenuItem::TTL;
#if TTA_ENABLED
  if (activityName == "TtaApps") return HomeMenuItem::TTA_APPS;
#endif
  return HomeMenuItem::NONE;
}

}  // namespace apps
