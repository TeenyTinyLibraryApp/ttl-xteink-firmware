// Shared screens and buttons for feed apps (Blogs, News). Reading only: fetching runs from One Sync or
// Settings > Apps Settings, never from inside the app.
// Home: a last "Sync now" row (the firmware draws it as the bottom button and runs the fetch), one rows-view row per
// source of Out/_index.tsv (column 1, in first-seen = list-view tab order) with its unread count. Confirm opens the
// focused source in the list view (mode POSTS). Buttons (fhButton, same in every feed app; manifest "back": "app"):
// Back = up one level (POSTS -> Home, Home -> exit), Confirm = open, Up/Down = one post (long = a page), Left/Right =
// page back/forward. fhScanIndex(1) also writes the Home widget, Out/_widget.txt,
// "<file>\t<source>\t<title>[\t<percent>]": the post to continue (Out/_open.txt, written by the firmware when the
// reader closes a post part-read, while it is unread), else a random unread post, else (all read) a random post; an
// empty file when there are no posts. Include after feed.h. Header-only; unused parts are dropped by the linker
// (--gc-sections).
#pragma once

enum { FH_HOME = 0, FH_POSTS = 1, FH_MAX_SOURCES = 22, FH_MAX_READ = 200, FH_ROW_TEXT = 48 };

static int32_t fhMode, fhGroups, fhUnread;
static int32_t fhAt[FH_MAX_SOURCES], fhGroupUnread[FH_MAX_SOURCES];
static uint32_t fhGroupHash[FH_MAX_SOURCES];
static uint32_t fhRead[FH_MAX_READ];
static int32_t fhReadCount;
static uint32_t fhSeed;      // widget pick: a different unread post on each scan
static char fhOpenName[64];  // Out/_open.txt: the post the reader closed part-read, and how far (1..99 %)
static int32_t fhOpenLen, fhOpenPct;
static int32_t fhCont;       // 1: Home shows the Continue Reading row (last article the reader closed)
static int32_t fhContSource, fhContRow, fhContPct;
static char fhLastName[64];
static int32_t fhLastLen, fhLastPct;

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

// Out/_widget.txt from the index line at `at` (-1 = no posts: an empty file); percent > 0 = part-read.
FEED_FN void fhWriteWidget(int32_t at, int32_t percent) {
  outOpen(TTL_STR("_widget.txt"));
  if (at >= 0) {
    readOpen(TTL_STR("_index.tsv"), 1);
    readPos = at;
    nextLine();
    const char *name, *source, *title;
    const int32_t nn = fhField(0, &name), sn = fhField(1, &source), tn = fhField(3, &title);
    put(name, nn);
    putRaw('\t');
    put(source, sn);  // the news source or blog name: Home shows it on the widget box
    putRaw('\t');
    put(title, tn);
    if (percent > 0) {
      putRaw('\t');
      putNum((uint32_t)percent);  // the progress line on the box's top border
    }
    putRaw('\n');
  }
  outFlush();
}

// Out/_open.txt, "<file>\t<percent>": kept only while part-read (1..99 %).
FEED_FN void fhReadOpen(void) {
  fhOpenLen = fhOpenPct = 0;
  readOpen(TTL_STR("_open.txt"), 1);
  if (nextLine() <= 0) return;
  const char *name, *pct;
  const int32_t nn = fhField(0, &name), pn = fhField(1, &pct);
  int32_t percent = 0;
  for (int32_t i = 0; i < pn && pct[i] >= '0' && pct[i] <= '9' && percent < 100; ++i)
    percent = percent * 10 + (pct[i] - '0');
  if (nn <= 0 || nn > (int32_t)sizeof(fhOpenName) || percent <= 0 || percent >= 100) return;
  for (int32_t i = 0; i < nn; ++i) fhOpenName[i] = name[i];
  fhOpenLen = nn;
  fhOpenPct = percent;
}

// Sources of Out/_index.tsv with their unread counts (read = file name listed in Out/read.txt);
// also the Home badge (total unread) and, when `widget` (app exit, fetch), the Home widget.
FEED_FN void fhScanIndex(int32_t widget) {
  fhReadCount = 0;
  readOpen(TTL_STR("read.txt"), 1);
  int32_t len;
  while ((len = nextLine()) >= 0 && fhReadCount < FH_MAX_READ)
    if (len > 0) fhRead[fhReadCount++] = fnv(line, len);
  fhGroups = fhUnread = 0;
  if (!fhSeed) fhSeed = (uint32_t)ttl_store_get(TTL_STR("ws"), 1) * 2654435761u + 1;
  if (widget) fhReadOpen();
  int32_t pick = -1, any = -1, posts = 0, cont = -1;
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
    fhSeed = fhSeed * 1103515245u + 12345u;  // reservoir sampling: each post equally likely
    if ((fhSeed >> 8) % (uint32_t)++posts == 0) any = at;
    if (fhIsRead(name, nn)) continue;
    ++fhGroupUnread[g];
    if (fhOpenLen && same(name, nn, fhOpenName, fhOpenLen)) cont = at;
    fhSeed = fhSeed * 1103515245u + 12345u;  // each unread post equally likely
    if ((fhSeed >> 8) % (uint32_t)++fhUnread == 0) pick = at;
  }
  ttl_badge_set(fhUnread);
  if (!widget) return;
  ttl_store_set(TTL_STR("ws"), (int32_t)(fhSeed >> 1));
  if (cont >= 0) {
    fhWriteWidget(cont, fhOpenPct);
  } else {
    fhWriteWidget(pick >= 0 ? pick : any, 0);
  }
}


// Last article the reader closed, Out/_open.txt "<file>\t<percent>", including a finished one (0 or 100).
FEED_FN void fhReadLast(void) {
  fhLastLen = fhLastPct = 0;
  readOpen(TTL_STR("_open.txt"), 1);
  if (nextLine() <= 0) return;
  const char *name, *pct;
  const int32_t nn = fhField(0, &name), pn = fhField(1, &pct);
  if (nn <= 0 || nn > (int32_t)sizeof(fhLastName)) return;
  int32_t percent = 0;
  for (int32_t i = 0; i < pn && pct[i] >= '0' && pct[i] <= '9' && percent < 100; ++i)
    percent = percent * 10 + (pct[i] - '0');
  for (int32_t i = 0; i < nn; ++i) fhLastName[i] = name[i];
  fhLastLen = nn;
  fhLastPct = percent;
}

// Toc row of fhLastName inside its source, matching DocListView::setCursor (section headings when 2+ sections).
FEED_FN void fhFindContinue(void) {
  fhCont = 0;
  fhContSource = fhContRow = fhContPct = 0;
  if (fhLastLen <= 0) return;
  int32_t groups = 0;
  uint32_t hashes[FH_MAX_SOURCES];
  int32_t targetGroup = -1, targetSeen = -1;
  char targetSection[48];
  int32_t targetSectionLen = 0;
  readOpen(TTL_STR("_index.tsv"), 1);
  int32_t len;
  while ((len = nextLine()) >= 0) {
    if (len <= 0 || line[0] == '#') continue;
    const char *name, *src, *section;
    const int32_t nn = fhField(0, &name), sn = fhField(1, &src), secn = fhField(2, &section);
    if (nn <= 0) continue;
    const uint32_t h = fnv(src, sn);
    int32_t g = 0;
    while (g < groups && hashes[g] != h) ++g;
    if (g == groups) {
      if (groups == FH_MAX_SOURCES) continue;
      hashes[groups++] = h;
    }
    if (same(name, nn, fhLastName, fhLastLen)) {
      targetGroup = g;
      targetSectionLen = secn < (int32_t)sizeof(targetSection) ? secn : (int32_t)sizeof(targetSection);
      for (int32_t i = 0; i < targetSectionLen; ++i) targetSection[i] = section[i];
    }
  }
  if (targetGroup < 0) return;

  uint32_t sections[16];
  int32_t sectionCount = 0;
  int32_t seen = 0;
  readOpen(TTL_STR("_index.tsv"), 1);
  while ((len = nextLine()) >= 0) {
    if (len <= 0 || line[0] == '#') continue;
    const char *name, *src, *section;
    const int32_t nn = fhField(0, &name), sn = fhField(1, &src), secn = fhField(2, &section);
    if (nn <= 0) continue;
    const uint32_t h = fnv(src, sn);
    int32_t g = 0;
    while (g < groups && hashes[g] != h) ++g;
    if (g != targetGroup) continue;
    const uint32_t sh = fnv(section, secn);
    int32_t k = 0;
    while (k < sectionCount && sections[k] != sh) ++k;
    if (k == sectionCount && sectionCount < 16) sections[sectionCount++] = sh;
    if (same(name, nn, fhLastName, fhLastLen)) targetSeen = seen;
    ++seen;
  }
  if (targetSeen < 0) return;
  int32_t row = targetSeen;
  if (sectionCount >= 2) {
    // Headings regroup articles by section, in first-seen section order.
    row = 0;
    for (int32_t s = 0; s < sectionCount; ++s) {
      ++row;  // heading
      readOpen(TTL_STR("_index.tsv"), 1);
      while ((len = nextLine()) >= 0) {
        if (len <= 0 || line[0] == '#') continue;
        const char *name, *src, *section;
        const int32_t nn = fhField(0, &name), sn = fhField(1, &src), secn = fhField(2, &section);
        if (nn <= 0) continue;
        int32_t g = 0;
        const uint32_t h = fnv(src, sn);
        while (g < groups && hashes[g] != h) ++g;
        if (g != targetGroup || fnv(section, secn) != sections[s]) continue;
        if (same(name, nn, fhLastName, fhLastLen)) {
          fhContSource = targetGroup;
          fhContRow = row;
          fhContPct = fhLastPct;
          fhCont = 1;
          return;
        }
        ++row;
      }
    }
    return;
  }
  fhContSource = targetGroup;
  fhContRow = row;
  fhContPct = fhLastPct;
  fhCont = 1;
}

FEED_FN void fhOpenContinue(void) {
  fhMode = FH_POSTS;
  ttl_store_set(TTL_STR("m"), FH_POSTS);
  ttl_store_set(TTL_STR("src"), fhContSource);
  ttl_store_set(TTL_STR("row"), fhContRow);
  ttl_view_open(TTL_STR("_index.tsv"), fhContSource, fhContRow);
  ttl_view_doc();
}

FEED_FN void fhShowHome(const char* empty, int32_t emptyLen) {
  fhMode = FH_HOME;
  ttl_store_set(TTL_STR("m"), FH_HOME);
  fhScanIndex(0);
  fhReadLast();
  fhFindContinue();
  ttl_rows_clear();
  if (fhCont) {
    readOpen(TTL_STR("_index.tsv"), 1);
    int32_t len;
    const char* title = "";
    int32_t tn = 0;
    while ((len = nextLine()) >= 0) {
      if (len <= 0 || line[0] == '#') continue;
      const char* name;
      const int32_t nn = fhField(0, &name);
      if (nn > 0 && same(name, nn, fhLastName, fhLastLen)) {
        tn = fhField(3, &title);
        break;
      }
    }
    ttl_rows_add(TTL_ROW_PROGRESS, fhContPct, 100, title, fhFit(title, tn));
  }
  if (fhGroups == 0) ttl_rows_add(TTL_ROW_HEADER, 0, 0, empty, emptyLen);
  for (int32_t g = 0; g < fhGroups; ++g) {
    readOpen(TTL_STR("_index.tsv"), 1);
    readPos = fhAt[g];
    nextLine();
    const char* src;
    const int32_t sn = fhField(1, &src);
    ttl_rows_add(TTL_ROW_COUNTER, fhGroupUnread[g], 0, src, fhFit(src, sn));
  }
  ttl_rows_add(TTL_ROW_CHECK, 0, 0,
               TTL_STR("Sync now"));  // selectable  // the bottom button (drawn and run by the firmware)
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

// One button for any feed app; `empty` is the Home text when there are no posts.
FEED_FN void fhButton(int32_t id, int32_t isLong, const char* empty, int32_t emptyLen) {
  if (fhMode == FH_HOME) {  // the firmware moves the rows focus
    const int32_t focus = ttl_rows_get(TTL_ROWS_FOCUS);
    if (id == TTL_BTN_BACK) ttl_exit();
    if (id == TTL_BTN_CONFIRM && fhCont && focus == 0) {
      fhOpenContinue();
      return;
    }
    const int32_t source = fhCont ? focus - 1 : focus;
    if (id == TTL_BTN_CONFIRM && source >= 0 && source < fhGroups) fhOpenPosts(source, 0);
    return;
  }
  switch (id) {
    case TTL_BTN_CONFIRM:
      ttl_view_doc();
      return;
    case TTL_BTN_BACK:
      fhShowHome(empty, emptyLen);
      return;
    case TTL_BTN_LEFT:
    case TTL_BTN_RIGHT:
      ttl_view_nav(TTL_VIEW_LONG_STEP, id == TTL_BTN_LEFT ? -1 : 1);
      break;
    case TTL_BTN_UP:
    case TTL_BTN_DOWN:
      ttl_view_nav(isLong ? TTL_VIEW_LONG_STEP : TTL_VIEW_STEP, id == TTL_BTN_UP ? -1 : 1);
      break;
    default:
      return;
  }
  fhSaveCursor();
}

// Hints for the current screen (Back, Confirm, Left, Right).
FEED_FN void fhHints(void) {
  if (fhMode == FH_POSTS) {
    ttl_ui_hints(TTL_STR("Back\nOpen\nPrev\nNext"));
  } else {
    ttl_ui_hints(TTL_STR("Back\nOpen\nUp\nDown"));
  }
}
