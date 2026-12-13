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

class GfxRenderer;

// Home's News / Blog boxes (TTL layer), built once when Home opens from each app's Out/_widget.txt (the apps with
// the widget on in Settings > Teeny Tiny Library > Home screen, <= 2); painting does no I/O.
namespace apps {

struct HomeRow {
  HomeMenuItem item = HomeMenuItem::NONE;  // WIDGET_1 / WIDGET_2
  uint8_t progress = 0;                    // 1..99 = part-read: the thin line on the box's top border
  char id[25] = {};                        // app id
  char doc[49] = {};                       // In/ article file
  char source[49] = {};                    // the feed's source (news source or blog name)
  char title[320] = {};                    // the article's title
};

inline constexpr size_t kMaxWidgets = 2;

struct HomeRows {
  std::array<HomeRow, kMaxWidgets> rows{};
  uint8_t widgets = 0;
};

void buildHomeRows(HomeRows& out);
const HomeRow* findRow(const HomeRows& rows, HomeMenuItem item);
// Opens the box's article in the reader (Back goes to its app), or the app when the file is gone.
void openRow(const HomeRow& row, ActivityManager& manager);
// Loads the Tamil UI fallback when a box shows Tamil text (Home calls it once, after buildHomeRows).
void prepareHomeFonts(GfxRenderer& renderer, const HomeRows& rows);
// Home item to land on when leaving a TTL screen by name (NONE when it is not one).
HomeMenuItem homeItemOfActivity(const std::string& activityName);
// An app's In/ document (an article), which is never a book on Home's book card.
bool isAppDocument(const std::string& path);

}  // namespace apps
