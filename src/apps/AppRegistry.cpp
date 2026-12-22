#include "apps/AppRegistry.h"

#include <FontCacheManager.h>
#include <HalStorage.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string_view>

#include "RecentBooksStore.h"
#include "activities/RenderLock.h"
#include "apps/NavPath.h"
#include "fontIds.h"
#include "ttl/TtlScriptFont.h"
#include "ttl/TtlSyncLog.h"
#include "ttl/TtlSyncNet.h"

#if TTA_ENABLED
#include "tta/TtaDocs.h"
#include "tta/TtaLimits.h"
#include "tta/TtaRegistry.h"
#endif

namespace apps {
namespace {

void copyText(char* out, const size_t capacity, const std::string_view text) {
  const size_t n = std::min(text.size(), capacity - 1);
  std::memcpy(out, text.data(), n);
  out[n] = '\0';
}

#if TTA_ENABLED
// A widget file is one short line; a longer one (Tamil titles are 3 bytes a letter) is read up to here.
constexpr uint32_t kWidgetFileMax = 512;  // source + a long Tamil title

// The part-read article the reader closed after the app last wrote its widget (Home reached by a long Back from
// the reader): its title and author come from the recent list. False when there is none.
bool continueFromReader(const char* appId, const tta::OpenDoc& open, const WidgetLine& line, HomeRow& row) {
  if (open.percent == 0 || open.file == line.doc) return false;
  const std::string path = tta::appPath(appId, "In", open.file);
  for (const RecentBook& book : RECENT_BOOKS.getBooks()) {
    if (book.path != path) continue;
    if (!Storage.exists(path.c_str())) return false;
    copyText(row.doc, sizeof(row.doc), open.file);
    copyText(row.source, sizeof(row.source), book.author);
    copyText(row.title, sizeof(row.title), book.title);
    row.progress = open.percent;
    return true;
  }
  return false;
}

// One box per app with the widget on: the article to continue, else the app's pick in Out/_widget.txt.
void addWidgets(HomeRows& out, const AppPrefs& prefs) {
  for (const AppPref& pref : prefs) {
    if (out.widgets == kMaxWidgets) return;
    if (!pref.widget || pref.removed || !Storage.exists(tta::appPath(pref.id, "System", "app.json").c_str())) continue;
    std::unique_ptr<uint8_t[]> data;
    uint32_t size = 0;
    WidgetLine line;
    const bool picked =
        tta::readFile(tta::appPath(pref.id, "Out", kWidgetFile), kWidgetFileMax, data, size, /*head=*/true) &&
        parseWidgetLine(std::string_view(reinterpret_cast<const char*>(data.get()), size), line);
    tta::OpenDoc open;
    const bool opened = tta::loadOpenDoc(pref.id, open);
    HomeRow& row = out.rows[out.widgets];
    row = HomeRow{};
    if (!(opened && continueFromReader(pref.id, open, line, row))) {
      if (!picked) continue;
      copyText(row.doc, sizeof(row.doc), line.doc);
      copyText(row.source, sizeof(row.source), line.source);
      copyText(row.title, sizeof(row.title), line.title);
      // The reader's latest word on this article beats the app's (written at its last exit).
      row.progress = opened && open.file == line.doc ? open.percent : line.progress;
    }
    row.item = static_cast<HomeMenuItem>(static_cast<int>(HomeMenuItem::WIDGET_1) + out.widgets);
    copyText(row.id, sizeof(row.id), pref.id);
    ++out.widgets;
  }
}
#endif

}  // namespace

void buildHomeRows(HomeRows& out) {
  out.widgets = 0;
#if TTA_ENABLED
  addWidgets(out, loadPrefs());
#endif
}

const HomeRow* findRow(const HomeRows& rows, const HomeMenuItem item) {
  for (uint8_t i = 0; i < rows.widgets; ++i) {
    if (rows.rows[i].item == item) return &rows.rows[i];
  }
  return nullptr;
}

void openRow(const HomeRow& row, ActivityManager& manager) {
#if TTA_ENABLED
  apps::navClear();  // opened from the Reading screen: not a Home News/Blogs path
  const std::string path = tta::appPath(row.id, "In", row.doc);
  if (Storage.exists(path.c_str())) {
    manager.goToReader(path);  // the end marks it read, Back goes to the app
  } else {
    manager.goToInstalledApp(row.id);
  }
#else
  (void)row;
  (void)manager;
#endif
}

HomeMenuItem homeItemOfActivity(const std::string& activityName) {
  if (activityName == "TtlSync" || activityName == "TtlSettings") return HomeMenuItem::SETTINGS_MENU;
  if (activityName == "AppsLauncher" || activityName == "TtaApp") return HomeMenuItem::APPS;
  return HomeMenuItem::NONE;
}

bool isAppDocument(const std::string& path) {
#if TTA_ENABLED
  return !tta::docOfInPath(path).appId.empty();
#else
  (void)path;
  return false;
#endif
}

bool homeNeedsTamilFont(const HomeRows& rows, const std::vector<RecentBook>& books) {
  std::vector<std::string> samples;
  samples.reserve(static_cast<size_t>(rows.widgets) * 2 + books.size() * 2);
  for (uint8_t i = 0; i < rows.widgets; ++i) {
    samples.emplace_back(rows.rows[i].title);
    samples.emplace_back(rows.rows[i].source);
  }
  for (const RecentBook& book : books) {
    samples.push_back(book.title);
    samples.push_back(book.author);
  }
  return ttl::ttlAnyNeedsTamilFont(samples);
}

bool ensureHomeTamilFont(GfxRenderer& renderer) {
  // No "is Tamil measurable" fast path: the built-in UI font draws a missing Tamil letter as a
  // replacement box with a width > 0, so that probe said "loaded" while Home drew boxes.
  // ttlRestoreTamilUiFont is cheap when the fallback is already registered.
  if (ttl::ttlRestoreTamilUiFont(renderer)) return true;
  ttlAppendSyncLog("home font: Tamil missing, retrying " + ttlsync::heapHint());
  if (auto* fcm = renderer.getFontCacheManager()) fcm->releaseSdFontCaches();
  const bool ok = ttl::ttlRestoreTamilUiFont(renderer, /*retry=*/true);
  ttlAppendSyncLog(std::string("home font: Tamil ") + (ok ? "restored " : "failed ") + ttlsync::heapHint());
  return ok;
}

void prepareHomeFonts(GfxRenderer& renderer, const HomeRows& rows, const std::vector<RecentBook>& books) {
  // Tamil titles (Continue Reading card or News/Blog boxes) need a Tamil SD family registered as
  // the UI fallback, else they draw as boxes after returning from an English book/article.
  if (!homeNeedsTamilFont(rows, books)) return;
  RenderLock lock;  // the render task must not draw while the UI fallback fonts are swapped
  ensureHomeTamilFont(renderer);
}

}  // namespace apps
