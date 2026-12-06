#pragma once

#include "activities/ActivityManager.h"
#include "components/themes/BaseTheme.h"

// Compile-time built-in apps (TTL app engine, S1). Each app is one const table
// row in AppRegistry.cpp; Home and the activity manager read the table instead
// of naming apps. Plain function pointers keep rows in flash with no heap.
namespace apps {

using OpenFn = void (*)(ActivityManager&);

// Optional second action on the app's Home row, drawn as a left/right split.
struct HomeSplit {
  const char* leftLabel;
  const char* rightLabel;
  UIIcon leftIcon;
  UIIcon rightIcon;
  OpenFn openRight;
};

struct BuiltinApp {
  const char* label;         // Home row text
  UIIcon icon;               // Home row icon
  HomeMenuItem homeItem;     // Home row to land on when the app returns
  const char* activityName;  // Activity::name of the app's main screen
  OpenFn open;               // Home row action (left half of a split row)
  const HomeSplit* split;    // nullptr for a plain row
};

}  // namespace apps
