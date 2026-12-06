#include "BookRelocate.h"

#include <HalStorage.h>
#include <Logging.h>

#include <functional>
#include <iterator>

#include "ClippingStore.h"
#include "CrossPointState.h"
#include "RecentBooksStore.h"
#include "sync/SyncEngine.h"
#include "util/BookmarkUtil.h"

std::string epubCachePathFor(const std::string& path) {
  return "/.crosspoint/epub_" + std::to_string(std::hash<std::string>{}(path));
}

bool relocateBookWithState(const std::string& srcPath, const std::string& dstPath, const std::string& oldCachePathIn) {
  const std::string oldCachePath = oldCachePathIn.empty() ? epubCachePathFor(srcPath) : oldCachePathIn;
  LOG_INF("BOOK", "Moving book: %s -> %s", srcPath.c_str(), dstPath.c_str());
  if (!ClippingStore::moveBook(srcPath, dstPath)) {
    LOG_ERR("BOOK", "Failed to move book and clippings");
    return false;
  }

  // Sidecars travel with the book: a protected book separated from its key no
  // longer opens, and sync reads the plugin metadata next to the book. A failed
  // move rolls everything back.
  static constexpr const char* SIDECARS[] = {".key", ".rights", ".meta.json"};
  for (size_t i = 0; i < std::size(SIDECARS); i++) {
    const std::string from = srcPath + SIDECARS[i];
    if (!Storage.exists(from.c_str())) continue;
    const std::string to = dstPath + SIDECARS[i];
    if (Storage.rename(from.c_str(), to.c_str())) continue;
    LOG_ERR("BOOK", "Failed to move sidecar %s -> %s", from.c_str(), to.c_str());
    for (size_t j = 0; j < i; j++) {
      Storage.rename((dstPath + SIDECARS[j]).c_str(), (srcPath + SIDECARS[j]).c_str());
    }
    if (!Storage.rename(dstPath.c_str(), srcPath.c_str())) {
      LOG_ERR("BOOK", "Failed to restore book after sidecar move failure: %s -> %s", dstPath.c_str(), srcPath.c_str());
    }
    return false;
  }

  const std::string newCachePath = epubCachePathFor(dstPath);
  bool cacheMoved = false;
  if (!oldCachePath.empty() && Storage.exists(oldCachePath.c_str())) {
    cacheMoved = Storage.rename(oldCachePath.c_str(), newCachePath.c_str());
    if (!cacheMoved) {
      LOG_ERR("BOOK", "Failed to rename cache dir %s -> %s (non-fatal)", oldCachePath.c_str(), newCachePath.c_str());
    }
  }

  // Bookmarks are stored under the book's path. Like the cache, a failed move
  // is not fatal: the book is already in place.
  const std::string oldBookmarkPath = BookmarkUtil::getBookmarkPath(srcPath);
  const std::string newBookmarkPath = BookmarkUtil::getBookmarkPath(dstPath);
  if (Storage.exists(oldBookmarkPath.c_str()) &&
      (Storage.exists(newBookmarkPath.c_str()) || !Storage.rename(oldBookmarkPath.c_str(), newBookmarkPath.c_str()))) {
    LOG_ERR("BOOK", "Failed to move bookmarks %s -> %s (non-fatal)", oldBookmarkPath.c_str(), newBookmarkPath.c_str());
  }

  RECENT_BOOKS.updatePath(srcPath, dstPath, oldCachePath, cacheMoved ? newCachePath : oldCachePath);
  syncEngine::sleepBookMoved(srcPath, dstPath);
  if (APP_STATE.openEpubPath == srcPath) {
    APP_STATE.openEpubPath = dstPath;
    APP_STATE.saveToFile();
  }
  return true;
}
