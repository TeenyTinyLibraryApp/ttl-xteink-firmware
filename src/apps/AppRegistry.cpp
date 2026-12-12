#include "apps/AppRegistry.h"

#include <HalStorage.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

#include "apps/AppIcon.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSystemFiles.h"

#if TTA_ENABLED
#include "tta/TtaRegistry.h"
#include "tta/engine/Engine.h"
#endif

namespace apps {
namespace {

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
// A widget file is one short line; a longer one (Tamil titles are 3 bytes a letter) is read up to here.
constexpr uint32_t kWidgetFileMax = 512;  // source + a 3-line Tamil title

// The dock's apps: indexes into `apps`, in dock order.
std::vector<size_t> dockApps(const AppPrefs& prefs, const std::vector<tta::AppEntry>& apps) {
  std::vector<std::string_view> ids(apps.size());
  std::transform(apps.begin(), apps.end(), ids.begin(),
                 [](const tta::AppEntry& app) { return std::string_view(app.id); });
  return dockOrder(prefs, ids, kDockApps);
}

void addApps(HomeRows& out, const AppPrefs& prefs, const int32_t today) {
  const std::vector<tta::AppEntry> apps = tta::scanApps();
  std::vector<ttl::TtlUpdate> updates;
  if (ttl::ttlHasPendingUpdate('A')) updates = ttl::ttlPendingUpdates();
  const std::vector<size_t> order = dockApps(prefs, apps);
  for (size_t i = 0; i < order.size(); ++i) {
    const tta::AppEntry& app = apps[order[i]];
    const auto item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::APP_1) + static_cast<int>(i));
    HomeRow& row = addRow(out, RowKind::App, item);
    row.icon = appIcon(app.id, app.icon, out.icons[i]);
    const AppPref* pref = findPref(prefs, app.id);
    row.badge = pref ? shownBadge(*pref, today) : 0;
    row.dot = ttl::ttlFindUpdate(updates, 'A', app.id) != nullptr;
    copyText(row.id, sizeof(row.id), app.id);
    copyText(row.label, sizeof(row.label), app.name);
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
    if (!tta::readFile(tta::appPath(pref.id, "Out", kWidgetFile), kWidgetFileMax, data, size, /*head=*/true) ||
        !parseWidgetLine(std::string_view(reinterpret_cast<const char*>(data.get()), size), line)) {
      continue;
    }
    tta::Manifest manifest;
    if (!tta::readManifest(pref.id, manifest)) continue;
    const auto item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::WIDGET_1) + out.widgets);
    HomeRow& row = addRow(out, RowKind::Widget, item);
    copyText(row.id, sizeof(row.id), pref.id);
    copyText(row.doc, sizeof(row.doc), line.doc);
    copyText(row.source, sizeof(row.source), line.source);
    copyText(row.title, sizeof(row.title), line.title);
    ++out.widgets;
  }
}
#endif

}  // namespace

void buildHomeRows(HomeRows& out) {
  out.count = out.widgets = 0;
#if TTA_ENABLED
  const AppPrefs prefs = loadPrefs();
  addWidgets(out, prefs);
#endif
  HomeRow& ttl = addRow(out, RowKind::Ttl, HomeMenuItem::TTL);
  ttl.icon = kTtlIcon;
  ttl.dot = ttl::ttlHasPendingUpdate('F');
  copyText(ttl.label, sizeof(ttl.label), "Teeny Tiny Library");
#if TTA_ENABLED
  addApps(out, prefs, tta::engine::today());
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
#if TTA_ENABLED
  const std::vector<tta::AppEntry> apps = tta::scanApps();
  const std::vector<size_t> order = dockApps(loadPrefs(), apps);
  for (size_t i = 0; i < order.size(); ++i) {
    if (appId != apps[order[i]].id) continue;
    item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::APP_1) + static_cast<int>(i));
    return true;
  }
#endif
  return false;
}

HomeMenuItem homeItemOfActivity(const std::string& activityName) {
  return activityName == "TtlSync" ? HomeMenuItem::TTL : HomeMenuItem::NONE;
}

void prepareHomeFonts(GfxRenderer& renderer, const HomeRows& rows) {
#if TTA_ENABLED
  // Tamil titles need a Tamil SD family registered as the UI fallback (as the app lists do), else they
  // draw as boxes. Only when a widget shows Tamil; the reader restores the saved font for other books.
  for (uint8_t i = 0; i < rows.widgets; ++i) {
    if (!ttl::ttlNeedsTamilFont("", std::string(rows.rows[i].title) + rows.rows[i].source)) continue;
    ttl::ttlApplyScriptFont(renderer, "ta", "");
    return;
  }
#else
  (void)renderer;
  (void)rows;
#endif
}

}  // namespace apps
