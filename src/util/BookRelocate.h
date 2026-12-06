#pragma once

#include <string>

// Moves a book file to a new path together with everything keyed by its path:
// clippings, sidecars (.key/.rights/.meta.json), the /.crosspoint/epub_<hash>
// reading cache (progress), bookmarks, RECENT_BOOKS, the sleep-book pointer,
// and the open-book path. A failed book or sidecar move rolls back and
// returns false; cache and bookmark moves are best-effort.
//
// oldCachePath: the book's cache dir; empty = derive it from srcPath.
bool relocateBookWithState(const std::string& srcPath, const std::string& dstPath,
                           const std::string& oldCachePath = std::string());

// "/.crosspoint/epub_<hash>" for an EPUB at path (same rule as Epub).
std::string epubCachePathFor(const std::string& path);
