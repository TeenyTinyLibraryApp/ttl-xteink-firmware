#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#ifndef TTA_ENABLED
#define TTA_ENABLED 0
#endif

#include "activities/ActivityManager.h"
#include "apps/AppPrefs.h"
#include "apps/AppTile.h"
#include "components/themes/BaseTheme.h"

// Home's app rows (TTL layer): Teeny Tiny Library, the pinned apps (apps.tsv, max kMaxPins, pin order),
// Apps. Built once when Home opens (prefs + <= 4 manifests and icons); painting does no I/O.
namespace apps {

enum class RowKind : uint8_t { Ttl, App, Apps };

struct HomeRow {
  RowKind kind = RowKind::Ttl;
  HomeMenuItem item = HomeMenuItem::NONE;
  UIIcon icon = Blocks;
  char id[25] = {};
  char label[48] = {};
};

inline constexpr size_t kMaxHomeRows = 2 + kMaxPins;

struct HomeRows {
  std::array<HomeRow, kMaxHomeRows> rows{};
  uint8_t count = 0;
  uint8_t icons[kMaxPins][128] = {};
  const uint8_t* slots[1 + kMaxPins] = {};  // slot 0 = TTL tile, 1.. = pinned apps (lent to the theme)
};

void buildHomeRows(HomeRows& out);
const HomeRow* findRow(const HomeRows& rows, HomeMenuItem item);
void openRow(const HomeRow& row, ActivityManager& manager);
// The Home row that opens the installed app `appId` (its pin); false when it is not pinned.
bool homeItemOfApp(const std::string& appId, HomeMenuItem& item);
// Home row to land on when leaving a TTL screen by name (NONE when it is not one).
HomeMenuItem homeItemOfActivity(const std::string& activityName);
// Built-in icon for a manifest "icon" name (Blocks when unknown).
UIIcon builtinIcon(const char* name);

}  // namespace apps
