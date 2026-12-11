// Shared home screen for feed apps (Blogs, News): one rows-view row per source of Out/_index.tsv
// (column 1, in first-seen = list-view tab order) with its unread count, then "Fetch new posts".
// Confirm opens the focused source in the list view (mode POSTS); long-press Confirm, or Confirm on
// the "Fetch new posts" row, runs the app's fetch. Left in POSTS goes back home (Back always exits).
// Include after feed.h. Header-only; unused parts are dropped by the linker (--gc-sections).
#pragma once

enum { FH_HOME = 0, FH_POSTS = 1, FH_MENU = 2, FH_MAX_SOURCES = 22, FH_MAX_READ = 200, FH_ROW_TEXT = 48 };

static int32_t fhMode, fhGroups, fhUnread;
static int32_t fhAt[FH_MAX_SOURCES], fhGroupUnread[FH_MAX_SOURCES];
static uint32_t fhGroupHash[FH_MAX_SOURCES];
static uint32_t fhRead[FH_MAX_READ];
static int32_t fhReadCount;

// Field k of the index line just read; its length (0 when missing).
FEED_FN int32_t fhField(int32_t k, const char** s) {
  int32_t start = 0, len = slen(line);
  for (int32_t i = 0; i <= len; ++i) {
    if (i < len && line[i] != '\t') continue;
    if (k-- == 0) {
      *s = line + start;
      return i - start;
    }
    start = i + 1;
  }
  *s = line;
  return 0;
}
FEED_FN int32_t fhFit(const char* s, int32_t n) {  // at most FH_ROW_TEXT bytes, never inside a UTF-8 letter
  if (n <= FH_ROW_TEXT) return n;
  n = FH_ROW_TEXT;
  while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;
  return n;
}
FEED_FN int32_t fhIsRead(const char* name, int32_t n) {
  const uint32_t h = fnv(name, n);
  for (int32_t i = 0; i < fhReadCount; ++i)
    if (fhRead[i] == h) return 1;
  return 0;
}

// Sources of Out/_index.tsv with their unread counts (read = file name listed in Out/read.txt);
// also the Home badge (total unread).
FEED_FN void fhScanIndex(void) {
  fhReadCount = 0;
  readOpen(TTL_STR("read.txt"), 1);
  int32_t len;
  while ((len = nextLine()) >= 0 && fhReadCount < FH_MAX_READ)
    if (len > 0) fhRead[fhReadCount++] = fnv(line, len);
  fhGroups = fhUnread = 0;
  readOpen(TTL_STR("_index.tsv"), 1);
  for (;;) {
    const int32_t at = readPos;
    if ((len = nextLine()) < 0) break;
    if (len <= 0 || line[0] == '#') continue;
    const char *name, *src;
    const int32_t nn = fhField(0, &name), sn = fhField(1, &src);
    if (nn <= 0) continue;
    const uint32_t h = fnv(src, sn);
    int32_t g = 0;
    while (g < fhGroups && fhGroupHash[g] != h) ++g;
    if (g == fhGroups) {
      if (fhGroups == FH_MAX_SOURCES) continue;
      fhGroupHash[fhGroups] = h;
      fhAt[fhGroups] = at;
      fhGroupUnread[fhGroups++] = 0;
    }
    if (!fhIsRead(name, nn)) ++fhGroupUnread[g], ++fhUnread;
  }
  ttl_badge_set(fhUnread);
}

FEED_FN void fhShowHome(const char* empty, int32_t emptyLen) {
  fhMode = FH_HOME;
  ttl_store_set(TTL_STR("m"), FH_HOME);
  fhScanIndex();
  ttl_rows_clear();
  if (fhGroups == 0) ttl_rows_add(TTL_ROW_HEADER, 0, 0, empty, emptyLen);
  for (int32_t g = 0; g < fhGroups; ++g) {
    readOpen(TTL_STR("_index.tsv"), 1);
    readPos = fhAt[g];
    nextLine();
    const char* src;
    const int32_t sn = fhField(1, &src);
    ttl_rows_add(TTL_ROW_COUNTER, fhGroupUnread[g], 0, src, fhFit(src, sn));
  }
  ttl_rows_add(TTL_ROW_TEXT, 0, 0, TTL_STR("Fetch new posts"));
}

FEED_FN void fhSaveCursor(void) {
  ttl_store_set(TTL_STR("src"), ttl_view_get(TTL_VIEW_SOURCE));
  ttl_store_set(TTL_STR("row"), ttl_view_get(TTL_VIEW_ROW));
}
FEED_FN void fhOpenPosts(int32_t source, int32_t at) {
  fhMode = FH_POSTS;
  ttl_store_set(TTL_STR("m"), FH_POSTS);
  ttl_view_open(TTL_STR("_index.tsv"), source, at);
}

// Confirm on home. Returns 1 when it started a fetch.
FEED_FN int32_t fhHomeConfirm(int32_t isLong) {
  const int32_t focus = ttl_rows_get(TTL_ROWS_FOCUS);
  if (isLong || focus < 0 || focus >= fhGroups || fhGroups == 0) {
    ttl_view_refresh();
    return 1;
  }
  fhOpenPosts(focus, 0);
  return 0;
}
