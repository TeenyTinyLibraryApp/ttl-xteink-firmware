#pragma once

#include <cstddef>
#include <string>

#ifndef TTA_ENABLED
#define TTA_ENABLED 0
#endif

#include "apps/BuiltinApp.h"

namespace apps {

struct AppList {
  const BuiltinApp* first;
  size_t size;
  const BuiltinApp* begin() const { return first; }
  const BuiltinApp* end() const { return first + size; }
};

// Number of built-in apps; lets Home size its row buffers at compile time.
inline constexpr size_t kBuiltinAppCount = TTA_ENABLED ? 3 : 2;

// Built-in apps in Home order.
AppList all();
const BuiltinApp* byHomeItem(HomeMenuItem item);
const BuiltinApp* byActivityName(const std::string& name);
// The Home row that opens the installed Teeny Tiny App `appId`; false when it has none.
bool homeItemOfApp(const std::string& appId, HomeMenuItem& item);
// Home row text: the label, plus the Teeny Tiny Apps badge on the Apps row ("Apps (2)") when set today.
const char* homeLabel(const BuiltinApp& app);

}  // namespace apps
