// News 2.1.0 (Newspapers home with unread counts, Newspapers / Page buttons; home rows in sdk/feedhome.h).
// News 2.0.0: Teeny Tiny Apps news reader (host API v4). Everything News-specific lives here: the
// portal's news list (feed.tsv), the fair cap of 60 articles, which files to fetch (articles and
// source logos, by version code), the newspaper headline (one 3-4 letter word big, picked by an FNV
// hash of the title; Tamil letters counted per syllable), the article index and the logo diagnostics.
// The firmware only runs the generic engine: the fetch queue, the card, the list view and the reader.
// Home lists the newspapers with unread counts; a newspaper opens the list view on its tab.
// Buttons: Confirm opens the focused article; long-press Confirm runs Deliver Now. Left in the list
// goes back to Newspapers; Right pages. The firmware marks an article read at its end (Out/read.txt).
#include "../sdk/feed.h"
#include "../sdk/feedhome.h"

#define READ_LIST TTL_STR("read.txt")
#define FEED TTL_STR("feed.tsv")
#define QUEUE TTL_STR("_fetch.tsv")
#define RESULTS TTL_STR("_fetched.tsv")
#define INDEX TTL_STR("_index.tsv")

enum {
  MAX_ARTICLES = 60,
  MAX_LINES = 200,
  MAX_SOURCES = 64,
  MAX_LOGOS = 24,
  LOGO_MAX_BYTES = 4096,
  FEED_MAX_BYTES = 262144
};

// Column 7: "<sourceId>:<code>" -> lengths; 0 when there is no usable logo.
static int32_t logoToken(int32_t* idLen, const char** code, int32_t* codeLen) {
  const char* t = row.f[6];
  const int32_t n = row.n[6];
  int32_t colon = -1;
  for (int32_t i = 0; i < n; ++i)
    if (t[i] == ':') colon = i;
  if (colon < 0) return 0;
  *idLen = colon;
  *code = t + colon + 1;
  *codeLen = n - colon - 1;
  // "logo-<id>-<code>.bmp" must stay a safe 48-byte file name.
  return safeId(t, colon, 48) && safeId(*code, *codeLen, 16) && 5 + colon + 1 + *codeLen + 4 <= 48;
}
static void putLogoName(int32_t idLen, const char* code, int32_t codeLen) {
  putz("logo-");
  put(row.f[6], idLen);
  putRaw('-');
  put(code, codeLen);
  putz(".bmp");
}

// ---- pass 1: which manifest lines to keep (fair newest-first cap per source) ----
static int32_t lineAt[MAX_LINES];
static unsigned char groupOf[MAX_LINES], keep[MAX_LINES];
static int32_t lines;
static void planArticles(void) {
  uint32_t sources[MAX_SOURCES];
  int32_t sourceCount = 0;
  lines = 0;
  readOpen(FEED, 0);
  for (;;) {
    const int32_t at = readPos;
    const int32_t len = nextLine();
    if (len < 0 || lines >= MAX_LINES) break;
    if (!splitRow(len)) continue;
    const uint32_t h = fnv(row.f[1], row.n[1]);
    int32_t g = 0;
    while (g < sourceCount && sources[g] != h) ++g;
    if (g == sourceCount && sourceCount < MAX_SOURCES) sources[sourceCount++] = h;
    if (g >= MAX_SOURCES) g = MAX_SOURCES - 1;
    lineAt[lines] = at;
    groupOf[lines] = (unsigned char)g;
    keep[lines] = lines < MAX_ARTICLES;
    ++lines;
  }
  if (lines <= MAX_ARTICLES) return;
  for (int32_t i = 0; i < lines; ++i) keep[i] = 0;
  int32_t kept = 0;
  for (int32_t round = 0; kept < MAX_ARTICLES; ++round) {
    int32_t any = 0;
    for (int32_t g = 0; g < sourceCount && kept < MAX_ARTICLES; ++g) {
      int32_t rank = 0;
      for (int32_t i = 0; i < lines; ++i) {
        if (groupOf[i] != g) continue;
        if (rank++ == round) {
          keep[i] = 1;
          ++kept;
          any = 1;
          break;
        }
      }
    }
    if (!any) break;
  }
}
static int32_t loadRow(int32_t i) {
  readPos = lineAt[i];
  return splitRow(nextLine());
}

// "news-<id>.epub" of the current row into name; its length.
static int32_t articleName(char* name) {
  int32_t n = 0;
  for (const char* p = "news-"; *p; ++p) name[n++] = *p;
  for (int32_t k = 0; k < row.n[0] && n < 58; ++k) name[n++] = row.f[0][k];
  for (const char* p = ".epub"; *p; ++p) name[n++] = *p;
  return n;
}
// ---- distinct source logos (first MAX_LOGOS in manifest order, like the built-in News before) ----
static uint32_t logoIds[MAX_LOGOS];
static int32_t logoCount;
static int32_t newLogo(int32_t idLen) {
  const uint32_t h = fnv(row.f[6], idLen);
  for (int32_t i = 0; i < logoCount; ++i)
    if (logoIds[i] == h) return 0;
  if (logoCount >= MAX_LOGOS) return 0;
  logoIds[logoCount++] = h;
  return 1;
}

// Stage 1: the queue of articles and logos.
static int32_t writeArticleQueue(void) {
  ttl_store_set(TTL_STR("ixf"), -1);  // a new run: the list is stale until stage 2 (or the next open) rebuilds it
  planArticles();
  outOpen(QUEUE);
  putz("T\tNewspaper\n");
  for (int32_t i = 0; i < lines; ++i) {
    if (!keep[i] || !loadRow(i)) continue;
    int32_t idLen = 0, codeLen = 0;
    const char* code = 0;
    const int32_t logo = logoToken(&idLen, &code, &codeLen);
    char name[64];
    const int32_t nn = articleName(name);
    const int32_t have = ttl_in_size(name, nn);  // on the card: expected = its size, so it skips
    putz("G\t/api/device/news/");
    putPercent(row.f[0], row.n[0]);
    putRaw('\t');
    put(name, nn);
    putRaw('\t');
    if (have >= 0) {
      putNum((uint32_t)have);
      putz("\t0\t-\n");  // no caption: no headline card for an article already on the card
      continue;
    }
    put(row.f[3], row.n[3]);
    putz("\t0\t-\t");
    put(row.f[1], row.n[1]);
    putRaw('\t');
    if (logo) putLogoName(idLen, code, codeLen);
    putRaw('\t');
    put(row.f[5], row.n[5]);
    putRaw('\t');
    putHeadline(row.f[4], row.n[4]);
    putRaw('\n');
  }
  logoCount = 0;
  for (int32_t i = 0; i < lines; ++i) {
    int32_t idLen = 0, codeLen = 0;
    const char* code = 0;
    if (!loadRow(i) || !logoToken(&idLen, &code, &codeLen) || !newLogo(idLen)) continue;
    putz("G\t/api/device/news/logo/");
    put(row.f[6], idLen);
    putz("?v=");
    put(code, codeLen);
    putRaw('\t');
    putLogoName(idLen, code, codeLen);
    putRaw('\t');
    // On the card: expected = its size, so an unchanged logo skips (a new version code is a new name).
    char lname[48];
    int32_t ln = 0;
    for (const char* p = "logo-"; *p; ++p) lname[ln++] = *p;
    for (int32_t k = 0; k < idLen; ++k) lname[ln++] = row.f[6][k];
    lname[ln++] = '-';
    for (int32_t k = 0; k < codeLen; ++k) lname[ln++] = code[k];
    for (const char* p = ".bmp"; *p; ++p) lname[ln++] = *p;
    const int32_t lhave = ttl_in_size(lname, ln);
    putNum(lhave >= 0 ? (uint32_t)lhave : 0);
    putRaw('\t');
    putNum(LOGO_MAX_BYTES);
    putz("\tb\n");
  }
  putz("P\tnews-\nP\tlogo-\n");
  outFlush();
  return outFailed ? 0 : TTL_FETCH_RUN;
}

// "logos want=N got=M", then "logo error <id>" for each logo that did not download.
static void logLogos(void) {
  int32_t got = 0;
  readOpen(RESULTS, 1);
  int32_t len;
  while ((len = nextLine()) >= 0) {
    if (len < 6 || !same(line, 5, "logo-", 5)) continue;
    int32_t tab = 0;
    while (tab < len && line[tab] != '\t') ++tab;
    if (tab >= len) continue;
    const char* word = line + tab + 1;
    const int32_t wn = len - tab - 1;
    if (same(word, wn, "ok", 2)) {
      ++got;
    } else if (!same(word, wn, "skip", 4)) {
      int32_t dash = tab;
      while (dash > 5 && line[dash] != '-') --dash;
      logPair("logo error ", line + 5, dash - 5);
    }
  }
  char text[40];
  int32_t n = 0;
  const int32_t parts[2] = {logoCount, got};
  for (int32_t k = 0; k < 2; ++k) {
    const char* label = k == 0 ? "logos want=" : " got=";
    for (int32_t i = 0; label[i]; ++i) text[n++] = label[i];
    char d[12];
    int32_t m = 0, v = parts[k];
    do {
      d[m++] = (char)('0' + v % 10);
      v /= 10;
    } while (v);
    while (m) text[n++] = d[--m];
  }
  ttl_sync_log(text, n);
}

// Stage 2: the list the reader shows, from the articles now on the card.
static void writeIndex(int32_t complete) {
  planArticles();
  outOpen(INDEX);
  logoCount = 0;
  for (int32_t i = 0; i < lines; ++i) {
    if (!loadRow(i)) continue;
    int32_t idLen = 0, codeLen = 0;
    const char* code = 0;
    if (logoToken(&idLen, &code, &codeLen)) newLogo(idLen);
    if (!keep[i]) continue;
    char file[64];
    int32_t fn = 0;
    const char* pre = "news-";
    for (int32_t k = 0; pre[k]; ++k) file[fn++] = pre[k];
    for (int32_t k = 0; k < row.n[0] && fn < 58; ++k) file[fn++] = row.f[0][k];
    const char* suf = ".epub";
    for (int32_t k = 0; suf[k]; ++k) file[fn++] = suf[k];
    if (ttl_in_size(file, fn) < 0) continue;
    put(file, fn);
    putRaw('\t');
    if (row.n[1] > 0) {
      put(row.f[1], row.n[1]);
    } else {
      putz("News");
    }
    putRaw('\t');
    if (row.n[2] > 0) {
      put(row.f[2], row.n[2]);
    } else {
      putz("Top");
    }
    putRaw('\t');
    put(row.f[4], row.n[4]);
    if (row.n[5] > 0) {
      putRaw('\t');
      put(row.f[5], row.n[5]);
    }
    putRaw('\n');
  }
  outFlush();
  if (!outFailed) {
    ttl_store_set(TTL_STR("ix"), 1);
    ttl_store_set(TTL_STR("ixf"), ttl_in_size(TTL_STR("feed.tsv")));  // the feed this list was built from
  }
  if (complete) logLogos();
}

// Stage 0: the current list decides the Tamil preload.
static int32_t listHasTamil(void) {
  if (ttl_store_get(TTL_STR("ix"), 0)) {
    readOpen(INDEX, 1);
  } else {
    readOpen(TTL_STR("news-index.tsv"), 0);
  }
  return openHasTamil();
}

// Stage 1: the fresh feed decides it (the first run has no list to look at).
static int32_t feedHasTamil(void) {
  readOpen(FEED, 0);
  return openHasTamil();
}

TTL_EXPORT(tta_on_fetch) int32_t tta_on_fetch(int32_t stage, int32_t status) {
  if (stage == 0) {
    outOpen(QUEUE);
    putz("T\tNewspaper\nG\t/api/device/news?format=tsv\tfeed.tsv\t0\t");
    putNum(FEED_MAX_BYTES);
    putz("\ta\n");
    outFlush();
    if (outFailed) return 0;
    return TTL_FETCH_RUN | (listHasTamil() ? TTL_FETCH_TAMIL << 8 : 0);
  }
  if (stage == 1) {
    if (status != TTL_FETCH_COMPLETE || !resultIs(FEED, "ok")) {
      ttl_sync_log(TTL_STR("news: no new list"));
      return 0;
    }
    const int32_t tamil = feedHasTamil();
    const int32_t run = writeArticleQueue();
    return run && tamil ? run | TTL_FETCH_TAMIL << 8 : run;
  }
  if (stage == 2 && status != TTL_FETCH_FAILED) {
    writeIndex(status == TTL_FETCH_COMPLETE);
    fhScanIndex();  // the tile badge counts the new posts without opening the app
  }
  return 0;
}

// ---- screens: Newspapers home (rows, sdk/feedhome.h) and one newspaper (the firmware list view) ----
static int32_t advance;  // 1: an article was finished since the last run, step to the next one once
static int32_t stamped;  // 1: this run already stored the read-list size

static int32_t readStamp(void) {
  const int32_t size = ttl_out_size(READ_LIST);
  return size < 0 ? 0 : size;
}

TTL_EXPORT(tta_init) void tta_init(void) {
  // A run that ran out of heap before stage 2 leaves the list stale: rebuild it here, on a fresh heap.
  const int32_t feedSize = ttl_in_size(TTL_STR("feed.tsv"));
  // Rebuild when the feed changed, ixf is missing (store lost) or the list file is missing or empty.
  if (feedSize >= 0 && (ttl_store_get(TTL_STR("ixf"), -1) != feedSize || ttl_out_size(INDEX) <= 0)) writeIndex(1);
  advance = readStamp() > ttl_store_get(TTL_STR("rs"), 0x7fffffff);  // first run: nothing to advance
  ttl_view_open(INDEX, ttl_store_get(TTL_STR("src"), 0), ttl_store_get(TTL_STR("row"), 0));
  if (ttl_store_get(TTL_STR("m"), FH_HOME) == FH_POSTS) {
    fhMode = FH_POSTS;
  } else {
    advance = 0;  // the next-unread step belongs to the article list
    fhShowHome(TTL_STR("No news yet."));
  }
}

TTL_EXPORT(tta_on_exit) void tta_on_exit(void) { fhScanIndex(); }  // tile badge = unread left

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  const int32_t isLong = kind == TTL_LONG;
  if (fhMode == FH_HOME) {
    if (id == TTL_BTN_CONFIRM) fhHomeConfirm(isLong);  // the firmware moves the focus
    return;
  }
  switch (id) {
    case TTL_BTN_CONFIRM:  // long press: Deliver Now
      if (isLong) {
        ttl_view_refresh();
      } else {
        ttl_view_doc();
      }
      return;
    case TTL_BTN_LEFT:
      fhShowHome(TTL_STR("No news yet."));
      return;
    case TTL_BTN_RIGHT:
      ttl_view_nav(TTL_VIEW_LONG_STEP, isLong ? -1 : 1);
      break;
    case TTL_BTN_UP:
    case TTL_BTN_DOWN:
      ttl_view_nav(isLong ? TTL_VIEW_SECTION_HOP : TTL_VIEW_STEP, id == TTL_BTN_UP ? -1 : 1);
      break;
    default:
      return;
  }
  fhSaveCursor();
}

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  if (fhMode == FH_POSTS && ttl_view_get(TTL_VIEW_ARTICLES) <= 0) fhShowHome(TTL_STR("No news yet."));
  if (advance && fhMode == FH_POSTS) {  // the list is loaded by now (the host serves view_open before drawing)
    advance = 0;
    ttl_view_nav(TTL_VIEW_NEXT_UNREAD, 1);
    fhSaveCursor();
  }
  advance = 0;
  if (!stamped) {  // once, after the host pruned the list, so a shrink never counts as reading
    stamped = 1;
    ttl_store_set(TTL_STR("rs"), readStamp());
  }
  ttl_ui_clear();
  if (fhMode == FH_POSTS) {
    ttl_ui_header(TTL_STR("Newspaper"));
    ttl_view_show();
    ttl_ui_hints(TTL_STR("Back\nOpen\nNewspapers\nPage"));
  } else {
    ttl_ui_header(TTL_STR("Newspapers"));
    ttl_rows_show();
    ttl_ui_hints(TTL_STR("Back\nOpen\nUp\nDown"));
  }
}
