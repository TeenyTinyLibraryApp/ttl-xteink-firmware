#include "apps/AppRegistry.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <utility>

#if TTA_ENABLED
#include "tta/engine/Engine.h"
#endif

namespace apps {
namespace {

// Home's "Newspaper" row opens this installed Teeny Tiny App; its split runs the app's fetch.
constexpr char kNewsApp[] = "news";

constexpr HomeSplit kNewsSplit{"Newspaper", "Deliver Now", Book, Wifi,
                               [](ActivityManager& manager) { manager.goToAppFetch(kNewsApp); }};

constexpr BuiltinApp kBuiltinApps[] = {
    {"News", Book, HomeMenuItem::NEWS, "TtlNews", [](ActivityManager& manager) { manager.goToInstalledApp(kNewsApp); }, &kNewsSplit},
    {"TTL Sync", Wifi, HomeMenuItem::TTL_SYNC, "TtlSync", [](ActivityManager& manager) { manager.goToTtlSync(); },
     nullptr},
#if TTA_ENABLED
    // Teeny Tiny Apps: one row; the Apps screen lists what the registry finds on the SD card.
    {"Apps", Blocks, HomeMenuItem::TTA_APPS, "TtaApps", [](ActivityManager& manager) { manager.goToTtaApps(); },
     nullptr},
#endif
};

static_assert(std::size(kBuiltinApps) == kBuiltinAppCount, "update kBuiltinAppCount in AppRegistry.h");

template <typename Match>
const BuiltinApp* findApp(Match match) {
  const auto it = std::find_if(std::begin(kBuiltinApps), std::end(kBuiltinApps), match);
  return it == std::end(kBuiltinApps) ? nullptr : it;
}

}  // namespace

AppList all() { return {kBuiltinApps, std::size(kBuiltinApps)}; }

const BuiltinApp* byHomeItem(const HomeMenuItem item) {
  return findApp([item](const BuiltinApp& app) { return app.homeItem == item; });
}

const BuiltinApp* byActivityName(const std::string& name) {
  return findApp([&name](const BuiltinApp& app) { return name == app.activityName; });
}

bool homeItemOfApp(const std::string& appId, HomeMenuItem& item) {
  if (appId != kNewsApp) return false;
  item = HomeMenuItem::NEWS;
  return true;
}

const char* homeLabel(const BuiltinApp& app) {
#if TTA_ENABLED
  const int32_t badge = app.homeItem == HomeMenuItem::TTA_APPS ? tta::engine::badge() : 0;
  if (badge > 0) {
    static char text[16];
    snprintf(text, sizeof(text), "%s (%d)", app.label, static_cast<int>(badge));
    return text;
  }
#endif
  return app.label;
}

}  // namespace apps
