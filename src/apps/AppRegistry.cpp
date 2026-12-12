#include "apps/AppRegistry.h"

#include <HalStorage.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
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

struct IconName {
  const char* name;
  UIIcon icon;
};
// Manifest icon names the theme has art for.
constexpr IconName kIcons[] = {{"Book", Book},         {"Recent", Recent},     {"Folder", Folder}, {"Library", Library},
                               {"Bookmark", Bookmark}, {"Settings", Settings}, {"Wifi", Wifi}};

HomeRow& addRow(HomeRows& out, const RowKind kind, const HomeMenuItem item) {
  HomeRow& row = out.rows[out.count++];
  row.kind = kind;
  row.item = item;
  return row;
}

void copyText(char* out, const size_t capacity, const std::string_view text) {
  const size_t n = std::min(text.size(), capacity - 1);
  std::memcpy(out, text.data(), n);
  out[n] = '\0';
}

#if TTA_ENABLED
constexpr uint32_t kWidgetFileMax = 256;

void addPins(HomeRows& out, const AppPrefs& prefs, const int32_t today) {
  const std::vector<std::string> pins = pinnedIds(prefs);
  for (size_t i = 0; i < pins.size(); ++i) {
    tta::Manifest manifest;
    if (!tta::readManifest(pins[i], manifest)) continue;  // removed behind our back: no icon
    const auto item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::PIN_1) + static_cast<int>(i));
    HomeRow& row = addRow(out, RowKind::App, item);
    row.icon = tta::readIcon(pins[i], out.icons[i]) ? out.icons[i] : kAppIcon;
    row.badge = shownBadge(*findPref(prefs, pins[i]), today);
    copyText(row.id, sizeof(row.id), pins[i]);
    copyText(row.label, sizeof(row.label), manifest.name);
  }
}

// One widget row per app with the widget on and an unread article in Out/_widget.txt.
void addWidgets(HomeRows& out, const AppPrefs& prefs) {
  for (const AppPref& pref : prefs) {
    if (out.widgets == kMaxWidgets) return;
    if (!pref.widget || pref.removed) continue;
    std::unique_ptr<uint8_t[]> data;
    uint32_t size = 0;
    WidgetLine line;
    if (!tta::readFile(tta::appPath(pref.id, "Out", kWidgetFile), kWidgetFileMax, data, size) ||
        !parseWidgetLine(std::string_view(reinterpret_cast<const char*>(data.get()), size), line)) {
      continue;
    }
    tta::Manifest manifest;
    if (!tta::readManifest(pref.id, manifest)) continue;
    const auto item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::WIDGET_1) + out.widgets);
    HomeRow& row = addRow(out, RowKind::Widget, item);
    copyText(row.id, sizeof(row.id), pref.id);
    copyText(row.doc, sizeof(row.doc), line.doc);
    std::snprintf(row.label, sizeof(row.label), "%s \xC2\xB7 %.*s", manifest.name.c_str(),
                  static_cast<int>(line.title.size()), line.title.data());
    ++out.widgets;
  }
}

// Apps tile badge: the unread counts of the apps that have no dock icon of their own.
uint8_t unpinnedBadge(const AppPrefs& prefs, const int32_t today) {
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
  out.count = out.menuRows = out.widgets = 0;
#if TTA_ENABLED
  const AppPrefs prefs = loadPrefs();
  const int32_t today = tta::engine::today();
  HomeRow& all = addRow(out, RowKind::Apps, HomeMenuItem::TTA_APPS);
  all.dot = ttl::ttlHasPendingUpdate('A');
  tileLabel(all.label, sizeof(all.label), "Apps", unpinnedBadge(prefs, today), all.dot ? " \xE2\x80\xA2" : "");
  out.menuRows = out.count;
  addWidgets(out, prefs);
#endif
  HomeRow& ttl = addRow(out, RowKind::Ttl, HomeMenuItem::TTL);
  ttl.icon = kTtlIcon;
  ttl.dot = ttl::ttlHasPendingUpdate('F');
  copyText(ttl.label, sizeof(ttl.label), "Teeny Tiny Library");
#if TTA_ENABLED
  addPins(out, prefs, today);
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
    case RowKind::Widget: {
      // The article opens in the reader like one picked in the app: the end marks it read, Back goes to the app.
      const std::string path = tta::appPath(row.id, "In", row.doc);
      if (Storage.exists(path.c_str())) {
        manager.goToReader(path);
      } else {
        manager.goToInstalledApp(row.id);
      }
      break;
    }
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
