// Blogs 1.0.0: Teeny Tiny Apps blog reader (host API v4). The portal lists the posts of the blogs the
// user follows (blogs.tsv: id, blog, author, categories, size, title, lang, published YYYY-MM-DD).
// Posts stay on the card until read or deleted; past 3 MB the oldest read posts go first. Home lists
// the blogs with unread counts; a blog opens the firmware list view on its tab. Long-press Confirm on
// a post: Keep (Out/keep.tsv, copied to the Library "Blogs" folder at TTL Sync) or Delete.
// Out/_gone.tsv holds the ids deleted or dropped here, so a fetch never brings them back.
#define FEED_FIELDS 8
#define FEED_MIN_FIELDS 8
#include "../sdk/feed.h"

#define LIST TTL_STR("blogs.tsv")
#define QUEUE TTL_STR("_fetch.tsv")
#define INDEX TTL_STR("_index.tsv")
#define GONE TTL_STR("_gone.tsv")
#define KEEP TTL_STR("keep.tsv")
#define READ_LIST TTL_STR("read.txt")

enum {
  MAX_POSTS = 150,
  MAX_READ = 200,
  MAX_GONE = 300,
  MAX_BLOGS = 22,
  ID_MAX = 24,
  ROW_TEXT = 48,
  BUDGET = 3 * 1024 * 1024,
  POST_MAX_BYTES = 524288,
  LIST_MAX_BYTES = 262144
};
enum { F_READ = 1, F_GONE = 2, F_WANT = 4 };
enum { HOME = 0, POSTS = 1, MENU = 2 };

// ---- ids, file names and the read / gone sets (FNV hashes of post ids) ----
static char file[ID_MAX + 11];  // "blog-<id>.epub"
static int32_t fileLen;
static int32_t postFile(const char* id, int32_t n) {
  if (!safeId(id, n, ID_MAX)) return 0;
  fileLen = 0;
  for (const char* p = "blog-"; *p; ++p) file[fileLen++] = *p;
  for (int32_t i = 0; i < n; ++i) file[fileLen++] = id[i];
  for (const char* p = ".epub"; *p; ++p) file[fileLen++] = *p;
  return 1;
}
// "blog-<id>.epub" -> the id's length (it starts at s + 5); 0 for any other name.
static int32_t idOfFile(const char* s, int32_t n) {
  return n > 10 && same(s, 5, "blog-", 5) && same(s + n - 5, 5, ".epub", 5) ? n - 10 : 0;
}

static uint32_t readSet[MAX_READ], goneSet[MAX_GONE];
static int32_t readCount, goneCount;
static int32_t inSet(const uint32_t* set, int32_t count, uint32_t h) {
  for (int32_t i = 0; i < count; ++i)
    if (set[i] == h) return 1;
  return 0;
}
static void loadRead(void) {
  readCount = 0;
  readOpen(READ_LIST, 1);
  int32_t len;
  while ((len = nextLine()) >= 0 && readCount < MAX_READ) {
    const int32_t n = idOfFile(line, len);
    if (n) readSet[readCount++] = fnv(line + 5, n);
  }
}
static void loadGone(void) {
  goneCount = 0;
  readOpen(GONE, 1);
  int32_t len;
  while ((len = nextLine()) >= 0 && goneCount < MAX_GONE)
    if (len > 0) goneSet[goneCount++] = fnv(line, len);
}

// ---- the portal list ----
static int32_t postAt[MAX_POSTS], postSize[MAX_POSTS], postHave[MAX_POSTS], postDate[MAX_POSTS];
static unsigned char postFlag[MAX_POSTS];
static int32_t posts;
static int32_t digits(const char* s, int32_t n) {  // "2026-12-11" -> 20261211, "2919" -> 2919
  int32_t v = 0;
  for (int32_t i = 0; i < n; ++i)
    if (s[i] >= '0' && s[i] <= '9' && v < 100000000) v = v * 10 + (s[i] - '0');
  return v;
}
static void scanList(void) {
  posts = 0;
  readOpen(LIST, 0);
  for (;;) {
    const int32_t at = readPos;
    const int32_t len = nextLine();
    if (len < 0 || posts >= MAX_POSTS) break;
    if (!splitRow(len) || !postFile(row.f[0], row.n[0])) continue;
    const uint32_t h = fnv(row.f[0], row.n[0]);
    postAt[posts] = at;
    postSize[posts] = digits(row.f[4], row.n[4]);
    postDate[posts] = digits(row.f[7], row.n[7]);
    postHave[posts] = ttl_in_size(file, fileLen);
    postFlag[posts] =
        (unsigned char)((inSet(readSet, readCount, h) ? F_READ : 0) | (inSet(goneSet, goneCount, h) ? F_GONE : 0));
    ++posts;
  }
}
static int32_t loadPost(int32_t i) {
  readOpen(LIST, 0);
  readPos = postAt[i];
  return splitRow(nextLine()) && postFile(row.f[0], row.n[0]);
}

// ---- retention: unread posts stay; past BUDGET the oldest read posts go, then the oldest new ones wait ----
static int32_t oldestWanted(int32_t onCard) {
  int32_t best = -1;
  for (int32_t i = 0; i < posts; ++i) {
    const int32_t f = postFlag[i];
    if (!(f & F_WANT) || (postHave[i] >= 0) != onCard || (onCard && !(f & F_READ))) continue;
    if (best < 0 || postDate[i] <= postDate[best]) best = i;  // same day: lower rows of a blog are older
  }
  return best;
}
static int32_t planPosts(int32_t* fresh, int32_t* dropped) {
  int32_t total = 0;
  *fresh = *dropped = 0;
  for (int32_t i = 0; i < posts; ++i) {
    if (postFlag[i] & F_GONE) continue;
    const int32_t size = postHave[i] >= 0 ? postHave[i] : postSize[i];
    if (postHave[i] < 0 && (size <= 0 || size > POST_MAX_BYTES)) continue;  // not ready on the portal
    postFlag[i] |= F_WANT;
    total += size;
  }
  for (int32_t i; total > BUDGET && (i = oldestWanted(1)) >= 0; ++*dropped) {
    postFlag[i] = (unsigned char)((postFlag[i] & ~F_WANT) | F_GONE);
    total -= postHave[i];
  }
  for (int32_t i; total > BUDGET && (i = oldestWanted(0)) >= 0;) {
    postFlag[i] &= (unsigned char)~F_WANT;  // not gone: it comes once space frees up
    total -= postSize[i];
  }
  for (int32_t i = 0; i < posts; ++i)
    if ((postFlag[i] & F_WANT) && postHave[i] < 0) ++*fresh;
  return total;
}

// Stage 1: every wanted post (on-card ones by their size, so they skip), then prune the rest.
static int32_t writeQueue(void) {
  outOpen(QUEUE);
  putz("T\tBlogs\n");
  for (int32_t i = 0; i < posts; ++i) {
    if (!(postFlag[i] & F_WANT) || !loadPost(i)) continue;
    putz("G\t/api/device/blogs/");
    putPercent(row.f[0], row.n[0]);
    putRaw('\t');
    put(file, fileLen);
    putRaw('\t');
    putNum((uint32_t)(postHave[i] >= 0 ? postHave[i] : postSize[i]));
    putRaw('\t');
    putNum(POST_MAX_BYTES);
    if (postHave[i] >= 0) {
      putz("\t-\n");
      continue;
    }
    putz("\t-\t");
    put(row.f[1], row.n[1]);
    putz("\t\t");
    put(row.f[6], row.n[6]);
    putRaw('\t');
    putHeadline(row.f[5], row.n[5]);
    putRaw('\n');
  }
  putz("P\tblog-\n");
  outFlush();
  return outFailed ? 0 : TTL_FETCH_RUN;
}
// Keeps only the gone ids the portal still lists.
static void writeGone(void) {
  outOpen(GONE);
  for (int32_t i = 0; i < posts; ++i) {
    if (!(postFlag[i] & F_GONE) || !loadPost(i)) continue;
    put(row.f[0], row.n[0]);
    putRaw('\n');
  }
  outFlush();
}

// ---- the list view's index: file, blog, "Posts", "title · author · categories", lang ----
static int32_t lower(int32_t c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int32_t isWord(const char* s, int32_t n, const char* w) {
  const int32_t wn = slen(w);
  if (n != wn) return 0;
  for (int32_t i = 0; i < n; ++i)
    if (lower(s[i]) != w[i]) return 0;
  return 1;
}
static void putPart(const char* s, int32_t n) {
  if (n <= 0) return;
  putz(" \xC2\xB7 ");
  put(s, n);
}
static void writeIndex(void) {
  readCount = 0;
  loadGone();
  scanList();
  outOpen(INDEX);
  for (int32_t i = 0; i < posts; ++i) {
    if ((postFlag[i] & F_GONE) || postHave[i] < 0 || !loadPost(i)) continue;
    put(file, fileLen);
    putRaw('\t');
    if (row.n[1] > 0) {
      put(row.f[1], row.n[1]);
    } else {
      putz("Blog");
    }
    putz("\tPosts\t");
    put(row.f[5], row.n[5]);
    // The portal sends the blog name when a post has no author; WordPress often says "admin".
    const int32_t an = row.n[2];
    if (!same(row.f[2], an, row.f[1], row.n[1]) && !isWord(row.f[2], an, "admin") &&
        !isWord(row.f[2], an, "administrator"))
      putPart(row.f[2], an);
    putPart(row.f[3], row.n[3]);
    if (row.n[6] > 0) {
      putRaw('\t');
      put(row.f[6], row.n[6]);
    }
    putRaw('\n');
  }
  outFlush();
  if (!outFailed) ttl_store_set(TTL_STR("ixf"), ttl_in_size(LIST));
}

static void logCounts(int32_t total, int32_t fresh, int32_t dropped) {
  const char* label[3] = {"blogs posts=", " new=", " dropped="};
  const int32_t value[3] = {total, fresh, dropped};
  char text[64];
  int32_t n = 0;
  for (int32_t k = 0; k < 3; ++k) {
    for (const char* p = label[k]; *p; ++p) text[n++] = *p;
    char d[12];
    int32_t m = 0;
    uint32_t v = (uint32_t)value[k];
    do {
      d[m++] = (char)('0' + v % 10);
      v /= 10;
    } while (v);
    while (m) text[n++] = d[--m];
  }
  ttl_sync_log(text, n);
}

TTL_EXPORT(tta_on_fetch) int32_t tta_on_fetch(int32_t stage, int32_t status) {
  if (stage == 0) {
    outOpen(QUEUE);
    putz("T\tBlogs\nG\t/api/device/blogs\tblogs.tsv\t0\t");
    putNum(LIST_MAX_BYTES);
    putz("\ta\n");
    outFlush();
    if (outFailed) return 0;
    readOpen(INDEX, 1);
    return TTL_FETCH_RUN | (openHasTamil() ? TTL_FETCH_TAMIL << 8 : 0);
  }
  if (stage == 1) {
    if (status != TTL_FETCH_COMPLETE || !resultIs(LIST, "ok")) {
      ttl_sync_log(TTL_STR("blogs: no new list"));
      return 0;
    }
    ttl_store_set(TTL_STR("ixf"), -1);  // stale until stage 2 (or the next open) rebuilds the index
    loadRead();
    loadGone();
    scanList();
    int32_t fresh = 0, dropped = 0;
    planPosts(&fresh, &dropped);
    logCounts(posts, fresh, dropped);
    writeGone();
    const int32_t run = writeQueue();
    readOpen(LIST, 0);
    return run && openHasTamil() ? run | TTL_FETCH_TAMIL << 8 : run;
  }
  if (stage == 2 && status != TTL_FETCH_FAILED) writeIndex();
  return 0;
}

// ---- screens: Home (rows), Posts (list view), Menu (rows) ----
static int32_t mode, blogs, unread, keepRow, deleteRow, backRow;
static int32_t blogAt[MAX_BLOGS], blogUnread[MAX_BLOGS];
static uint32_t blogHash[MAX_BLOGS];
static const char* note;
static char menuId[ID_MAX + 1];
static int32_t menuIdLen;

// Field k of the index line just read; its length (0 when missing).
static int32_t field(int32_t k, const char** s) {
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
static int32_t fit(const char* s, int32_t n) {  // at most ROW_TEXT bytes, never inside a UTF-8 letter
  if (n <= ROW_TEXT) return n;
  n = ROW_TEXT;
  while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;
  return n;
}

// Blogs in index order (the list view's tab order) with their unread counts.
static void scanIndex(void) {
  loadRead();
  blogs = unread = 0;
  readOpen(INDEX, 1);
  for (;;) {
    const int32_t at = readPos;
    if (nextLine() < 0) break;
    const char *name, *blog;
    const int32_t nn = field(0, &name), bn = field(1, &blog), id = idOfFile(name, nn);
    if (!id) continue;
    const uint32_t h = fnv(blog, bn);
    int32_t g = 0;
    while (g < blogs && blogHash[g] != h) ++g;
    if (g == blogs) {
      if (blogs == MAX_BLOGS) continue;
      blogHash[blogs] = h;
      blogAt[blogs] = at;
      blogUnread[blogs++] = 0;
    }
    if (!inSet(readSet, readCount, fnv(name + 5, id))) ++blogUnread[g], ++unread;
  }
  ttl_badge_set(unread);
}
static void showHome(void) {
  mode = HOME;
  ttl_store_set(TTL_STR("m"), HOME);
  scanIndex();
  ttl_rows_clear();
  if (blogs == 0) ttl_rows_add(TTL_ROW_HEADER, 0, 0, TTL_STR("No posts yet. Add blogs at the portal."));
  for (int32_t g = 0; g < blogs; ++g) {
    readOpen(INDEX, 1);
    readPos = blogAt[g];
    nextLine();
    const char* blog;
    const int32_t bn = field(1, &blog);
    ttl_rows_add(TTL_ROW_COUNTER, blogUnread[g], 0, blog, fit(blog, bn));
  }
  ttl_rows_add(TTL_ROW_TEXT, 0, 0, TTL_STR("Fetch new posts"));
}

static void saveCursor(void) {
  ttl_store_set(TTL_STR("src"), ttl_view_get(TTL_VIEW_SOURCE));
  ttl_store_set(TTL_STR("row"), ttl_view_get(TTL_VIEW_ROW));
}
static void openPosts(int32_t source, int32_t at) {
  mode = POSTS;
  ttl_store_set(TTL_STR("m"), POSTS);
  ttl_view_open(INDEX, source, at);
}

static int32_t isKept(void) {
  readOpen(KEEP, 1);
  int32_t len;
  while ((len = nextLine()) >= 0)
    if (same(line, len, menuId, menuIdLen)) return 1;
  return 0;
}
static void showMenu(const char* title, int32_t tn) {
  mode = MENU;
  ttl_rows_clear();
  ttl_rows_add(TTL_ROW_HEADER, 0, 0, title, fit(title, tn));
  if (isKept()) {
    keepRow = -1;
    ttl_rows_add(TTL_ROW_HEADER, 0, 0, TTL_STR("Kept. In Library after TTL Sync."));
  } else {
    keepRow = ttl_rows_add(TTL_ROW_TEXT, 0, 0, TTL_STR("Keep in Library"));
  }
  deleteRow = ttl_rows_add(TTL_ROW_TEXT, 0, 0, TTL_STR("Delete"));
  backRow = ttl_rows_add(TTL_ROW_TEXT, 0, 0, TTL_STR("Back"));
}
// The focused post: the n-th index line of the focused blog (one section, so TOC row = post).
static void openMenu(void) {
  saveCursor();  // Delete and Back return here
  const int32_t source = ttl_view_get(TTL_VIEW_SOURCE), at = ttl_view_get(TTL_VIEW_ROW);
  uint32_t current = 0;
  int32_t sources = 0, n = 0;
  readOpen(INDEX, 1);
  while (nextLine() >= 0) {
    const char *name, *blog;
    const int32_t nn = field(0, &name), bn = field(1, &blog), id = idOfFile(name, nn);
    if (!id || id > ID_MAX) continue;
    const uint32_t h = fnv(blog, bn);
    if (sources == 0 || h != current) {  // the index lists each blog's posts together
      current = h;
      ++sources;
      n = 0;
    }
    if (sources - 1 != source || n++ != at) continue;
    for (menuIdLen = 0; menuIdLen < id; ++menuIdLen) menuId[menuIdLen] = name[5 + menuIdLen];
    const char* title;
    const int32_t tn = field(3, &title);
    showMenu(title, tn);
    return;
  }
}
static void menuChoice(void) {
  const int32_t focus = ttl_rows_get(TTL_ROWS_FOCUS);
  const int32_t source = ttl_store_get(TTL_STR("src"), 0), at = ttl_store_get(TTL_STR("row"), 0);
  if (focus == keepRow) {
    char text[ID_MAX + 1];
    for (int32_t i = 0; i < menuIdLen; ++i) text[i] = menuId[i];
    text[menuIdLen] = '\n';
    if (ttl_out_write(KEEP, text, menuIdLen + 1, 1) == 0) note = "Kept";
  } else if (focus == deleteRow) {
    char text[ID_MAX + 1];
    for (int32_t i = 0; i < menuIdLen; ++i) text[i] = menuId[i];
    text[menuIdLen] = '\n';
    if (ttl_out_write(GONE, text, menuIdLen + 1, 1) == 0) {
      writeIndex();
      note = "Deleted";
    }
  } else if (focus != backRow) {
    return;
  }
  openPosts(source, at);
}

TTL_EXPORT(tta_init) void tta_init(void) {
  // A run that ran out of heap before stage 2 leaves the index stale: rebuild it here, on a fresh heap.
  const int32_t listSize = ttl_in_size(LIST);
  if (listSize >= 0 && (ttl_store_get(TTL_STR("ixf"), -1) != listSize || ttl_out_size(INDEX) <= 0)) writeIndex();
  ttl_view_open(INDEX, ttl_store_get(TTL_STR("src"), 0), ttl_store_get(TTL_STR("row"), 0));
  if (ttl_store_get(TTL_STR("m"), HOME) == POSTS) {
    mode = POSTS;
    scanIndex();  // the Home badge
  } else {
    showHome();
  }
}

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  const int32_t isLong = kind == TTL_LONG;
  note = 0;
  if (mode == HOME) {
    if (id != TTL_BTN_CONFIRM) return;  // the firmware moves the focus
    const int32_t focus = ttl_rows_get(TTL_ROWS_FOCUS);
    if (isLong || focus < 0 || focus >= blogs || blogs == 0) {
      ttl_view_refresh();
    } else {
      openPosts(focus, 0);
    }
    return;
  }
  if (mode == MENU) {
    if (id == TTL_BTN_CONFIRM) menuChoice();
    return;
  }
  switch (id) {
    case TTL_BTN_CONFIRM:
      if (isLong) {
        openMenu();
      } else {
        ttl_view_doc();
      }
      return;
    case TTL_BTN_LEFT:
      showHome();
      return;
    case TTL_BTN_RIGHT:
      ttl_view_nav(TTL_VIEW_LONG_STEP, isLong ? -1 : 1);
      return;
    case TTL_BTN_UP:
    case TTL_BTN_DOWN:
      ttl_view_nav(isLong ? TTL_VIEW_LONG_STEP : TTL_VIEW_STEP, id == TTL_BTN_UP ? -1 : 1);
      return;
    default:
      return;
  }
}

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  if (mode == POSTS && ttl_view_get(TTL_VIEW_ARTICLES) <= 0) showHome();  // the last post was deleted
  if (mode == POSTS) saveCursor();                                        // after the host moved the cursor
  ttl_ui_clear();
  if (note) {
    char text[24];
    int32_t n = 0;
    for (const char* p = "Blogs \xC2\xB7 "; *p; ++p) text[n++] = *p;
    for (const char* p = note; *p && n < 23; ++p) text[n++] = *p;
    ttl_ui_header(text, n);
  } else {
    ttl_ui_header(TTL_STR("Blogs"));
  }
  if (mode == POSTS) {
    ttl_view_show();
    ttl_ui_hints(TTL_STR("Back\nOpen\nBlogs\nPage"));
  } else {
    ttl_rows_show();
    if (mode == MENU) {
      ttl_ui_hints(TTL_STR("Back\nSelect\nUp\nDown"));
    } else {
      ttl_ui_hints(TTL_STR("Back\nOpen\nUp\nDown"));
    }
  }
}
