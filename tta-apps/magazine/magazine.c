// Magazine 1.0.0: articles saved from the TTL Chrome extension, one EPUB each, grouped into monthly
// issues "<Topic> - <Mon YY>" (e.g. AI - Dec 26). The portal lists them in the blogs TSV format
// (magazine.tsv: id, issue, author, site, size, title, lang, saved YYYY-MM-DD), so this app is the Blogs
// 1.5.0 fetch/index logic with mag-<id>.epub files and /api/device/magazine. Reading only (sdk/feedhome.h).
// Out/_gone.tsv holds the ids dropped here, so a fetch never brings them back.
#define FEED_FIELDS 8
#define FEED_MIN_FIELDS 8
#include "../sdk/feed.h"
#include "../sdk/feedhome.h"

#define LIST TTL_STR("magazine.tsv")
#define QUEUE TTL_STR("_fetch.tsv")
#define INDEX TTL_STR("_index.tsv")
#define GONE TTL_STR("_gone.tsv")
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

// ---- ids, file names and the read / gone sets (FNV hashes of post ids) ----
static char file[ID_MAX + 11];  // "mag-<id>.epub"
static int32_t fileLen;
static int32_t postFile(const char* id, int32_t n) {
  if (!safeId(id, n, ID_MAX)) return 0;
  fileLen = 0;
  for (const char* p = "mag-"; *p; ++p) file[fileLen++] = *p;
  for (int32_t i = 0; i < n; ++i) file[fileLen++] = id[i];
  for (const char* p = ".epub"; *p; ++p) file[fileLen++] = *p;
  return 1;
}
// "mag-<id>.epub" -> the id's length (it starts at s + 4); 0 for any other name.
static int32_t idOfFile(const char* s, int32_t n) {
  return n > 9 && same(s, 4, "mag-", 4) && same(s + n - 5, 5, ".epub", 5) ? n - 9 : 0;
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
    if (n) readSet[readCount++] = fnv(line + 4, n);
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
  putz("T\tMagazine\n");
  for (int32_t i = 0; i < posts; ++i) {
    if (!(postFlag[i] & F_WANT) || !loadPost(i)) continue;
    putz("G\t/api/device/magazine/");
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
  putz("P\tmag-\n");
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
// 1.4.2: which posts are on the card, with no card check per post (each ttl_in_size is a card open, and a missing
// file costs a full directory scan: ~24 failed posts in the fetch results ran tta_init past its 1 s budget in 1.4.1).
// A post the last fetch results (Out/_fetched.tsv, "<file>\t<ok|skip|error|...>") name is on the card when it was
// saved (ok) or kept (skip). A post they do not name (stage 1 deferred, or a cut-off run) is on the card when the
// old index lists it: only a stage 1 queue adds posts, and it prunes only after a complete run. Only with neither
// file (the first open after an upgrade) is each post checked on the card.
enum { MAX_KNOWN = 2 * MAX_POSTS };
static uint32_t knownHash[MAX_KNOWN];
static unsigned char knownHave[MAX_KNOWN];
static int32_t knownCount;
static int32_t knownAt(uint32_t h) {
  for (int32_t i = 0; i < knownCount; ++i)
    if (knownHash[i] == h) return i;
  return -1;
}
// Post files named in the first field of an Out/ file; earlier entries win (results before the old index).
static void know(const char* name, int32_t len, int32_t results) {
  readOpen(name, len, 1);
  int32_t n;
  while ((n = nextLine()) >= 0 && knownCount < MAX_KNOWN) {
    int32_t tab = 0;
    while (tab < n && line[tab] != '\t') ++tab;
    if (!idOfFile(line, tab)) continue;
    const uint32_t h = fnv(line, tab);
    if (knownAt(h) >= 0) continue;
    const char* word = line + tab + 1;
    const int32_t wn = n - tab - 1;
    knownHash[knownCount] = h;
    knownHave[knownCount++] = (unsigned char)(!results || same(word, wn, "ok", 2) || same(word, wn, "skip", 4));
  }
}
static int32_t noCardHints(void) { return ttl_out_size(TTL_STR("_fetched.tsv")) < 0 && ttl_out_size(INDEX) < 0; }
static int32_t checkCard;  // neither file: check each post on the card
static void loadHave(void) {
  knownCount = 0;
  checkCard = noCardHints();
  if (checkCard) return;
  know(TTL_STR("_fetched.tsv"), 1);
  know(INDEX, 0);  // read before writeIndex truncates it
}
static int32_t onCard(void) {  // the post in `file`
  if (checkCard) return ttl_in_size(file, fileLen) >= 0;
  const int32_t k = knownAt(fnv(file, fileLen));
  return k >= 0 && knownHave[k];
}

// One pass over the list, never a re-open per post (1.3.0 re-opened and seeked the list per post, which ran past
// the 1 s call budget on ~70 posts when tta_init rebuilt the index), and no card check per post (see loadHave).
static void writeIndex(void) {
  loadGone();
  loadHave();
  outOpen(INDEX);
  readOpen(LIST, 0);
  int32_t len, listed = 0;
  while ((len = nextLine()) >= 0 && listed < MAX_POSTS) {
    if (!splitRow(len) || !postFile(row.f[0], row.n[0])) continue;
    ++listed;
    if (inSet(goneSet, goneCount, fnv(row.f[0], row.n[0])) || !onCard()) continue;
    put(file, fileLen);
    putRaw('\t');
    if (row.n[1] > 0) {
      put(row.f[1], row.n[1]);
    } else {
      putz("Magazine");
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
  const char* label[3] = {"magazine articles=", " new=", " dropped="};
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
    putz("T\tMagazine\nG\t/api/device/magazine\tmagazine.tsv\t0\t");
    putNum(LIST_MAX_BYTES);
    putz("\ta\n");
    outFlush();
    if (outFailed) return 0;
    readOpen(INDEX, 1);
    return TTL_FETCH_RUN | (openHasTamil() ? TTL_FETCH_TAMIL << 8 : 0);
  }
  if (stage == 1) {
    if (status != TTL_FETCH_COMPLETE || !resultIs(LIST, "ok")) {
      ttl_sync_log(TTL_STR("magazine: no new list"));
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
  if (stage == 2 && status != TTL_FETCH_FAILED) {
    writeIndex();
    fhScanIndex(1);  // the tile badge and widget count the new posts without opening the app
  }
  return 0;
}

// ---- screens: Home (rows) and Posts (list view), both in sdk/feedhome.h ----
TTL_EXPORT(tta_init) void tta_init(void) {
  // A run that ran out of heap before stage 2 leaves the index stale: rebuild it here, on a fresh heap.
  const int32_t listSize = ttl_in_size(LIST);
  if (listSize >= 0 && (ttl_store_get(TTL_STR("ixf"), -1) != listSize || ttl_out_size(INDEX) <= 0)) {
    // With neither fetch results nor an old index the rebuild checks every post on the card, which can pass the
    // call budget on a full card. Try it once: if that try was cut off, keep an empty index instead of retrying on
    // every open. The next fetch writes fresh results, and its stage 2 (or the next open) rebuilds.
    const int32_t slow = noCardHints();
    if (slow && ttl_store_get(TTL_STR("ixr"), 0) == listSize + 1) {
      if (ttl_out_size(INDEX) < 0) {
        outOpen(INDEX);
        outFlush();
      }
      ttl_store_set(TTL_STR("ixf"), listSize);
    } else {
      if (slow) ttl_store_set(TTL_STR("ixr"), listSize + 1);
      writeIndex();
      ttl_store_set(TTL_STR("ixr"), 0);
    }
  }
  ttl_view_open(INDEX, ttl_store_get(TTL_STR("src"), 0), ttl_store_get(TTL_STR("row"), 0));
  if (ttl_store_get(TTL_STR("m"), FH_HOME) == FH_POSTS) {
    fhMode = FH_POSTS;
    fhScanIndex(0);  // the Home badge
  } else {
    fhShowHome(TTL_STR("No articles yet. Save some with the extension."));
  }
}

TTL_EXPORT(tta_on_exit) void tta_on_exit(void) { fhScanIndex(1); }  // tile badge and widget = unread left

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  fhButton(id, kind == TTL_LONG, TTL_STR("No articles yet. Save some with the extension."));
}

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  if (fhMode == FH_POSTS && ttl_view_get(TTL_VIEW_ARTICLES) <= 0)
    fhShowHome(TTL_STR("No articles yet. Save some with the extension."));  // the last post was pruned
  if (fhMode == FH_POSTS) fhSaveCursor();                                   // after the host moved the cursor
  ttl_ui_clear();
  ttl_ui_header(TTL_STR("Magazine"));
  if (fhMode == FH_POSTS) {
    ttl_view_show();
  } else {
    ttl_rows_show();
  }
  fhHints();
}
