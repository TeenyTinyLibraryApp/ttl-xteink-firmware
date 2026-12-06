#include "apps/AppRegistry.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "ttl/TtlSyncCore.h"

namespace apps {
namespace {

constexpr HomeSplit kNewsSplit{"Newspaper", "Deliver Now", Book, Wifi, [](ActivityManager& manager) {
                                 ttl::TtlNewsResume resume;
                                 resume.startRefresh = true;
                                 manager.goToNews(std::move(resume));
                               }};

constexpr BuiltinApp kBuiltinApps[] = {
    {"News", Book, HomeMenuItem::NEWS, "TtlNews", [](ActivityManager& manager) { manager.goToNews(); }, &kNewsSplit},
    {"TTL Sync", Wifi, HomeMenuItem::TTL_SYNC, "TtlSync", [](ActivityManager& manager) { manager.goToTtlSync(); },
     nullptr},
    {"Click", Recent, HomeMenuItem::CLICK, "Click", [](ActivityManager& manager) { manager.goToClick(); }, nullptr},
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

}  // namespace apps
