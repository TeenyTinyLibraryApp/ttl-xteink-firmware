// News 2.0.0: Teeny Tiny Apps news reader (host API v4). Everything News-specific lives here: the
// portal's news list (feed.tsv), the fair cap of 60 articles, which files to fetch (articles and
// source logos, by version code), the newspaper headline (one 3-4 letter word big, picked by an FNV
// hash of the title; Tamil letters counted per syllable), the article index and the logo diagnostics.
// The firmware only runs the generic engine: the fetch queue, the card, the list view and the reader.
// Buttons: Confirm opens the focused article; long-press Confirm (or Confirm on an empty list) runs
// Deliver Now. The firmware marks an article read at its end (Out/read.txt).
#include "../sdk/ttl.h"

#define READ_LIST TTL_STR("read.txt")
#define FEED TTL_STR("feed.tsv")
#define QUEUE TTL_STR("_fetch.tsv")
#define RESULTS TTL_STR("_fetched.tsv")
#define INDEX TTL_STR("_index.tsv")

enum { MAX_ARTICLES = 60, MAX_LINES = 200, MAX_SOURCES = 64, MAX_LOGOS = 24, LINE_CAP = 1024, CHUNK = 1024,
       OUT_CAP = 2048, LOGO_MAX_BYTES = 4096, FEED_MAX_BYTES = 262144 };

// ---- small string helpers (no libc) ----
static int32_t slen(const char* s) {
  int32_t n = 0;
  while (s[n]) ++n;
  return n;
}
static int32_t same(const char* a, int32_t an, const char* b, int32_t bn) {
  if (an != bn) return 0;
  for (int32_t i = 0; i < an; ++i)
    if (a[i] != b[i]) return 0;
  return 1;
}
static uint32_t fnv(const char* s, int32_t n) {
  uint32_t h = 2166136261u;
  for (int32_t i = 0; i < n; ++i) h = (h ^ (unsigned char)s[i]) * 16777619u;
  return h;
}

// ---- buffered output to one Out/ file ----
static char out[OUT_CAP];
static int32_t outLen, outFailed, outAppend;
static const char* outName;
static int32_t outNameLen;
static void outOpen(const char* name, int32_t len) {
  outName = name;
  outNameLen = len;
  outLen = outFailed = outAppend = 0;
}
static void outFlush(void) {
  if (outLen == 0 && outAppend) return;
  if (ttl_out_write(outName, outNameLen, out, outLen, outAppend) < 0) outFailed = 1;
  outAppend = 1;
  outLen = 0;
}
static void put(const char* s, int32_t n) {
  for (int32_t i = 0; i < n; ++i) {
    if (outLen == OUT_CAP) outFlush();
    const char c = s[i];
    out[outLen++] = (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;  // fields never break the TSV
  }
}
static void putRaw(char c) {
  if (outLen == OUT_CAP) outFlush();
  out[outLen++] = c;
}
// Literals only: their tabs and newlines are the TSV structure.
static void putz(const char* s) {
  while (*s) putRaw(*s++);
}
static void putNum(uint32_t v) {
  char d[12];
  int32_t n = 0;
  do {
    d[n++] = (char)('0' + v % 10);
    v /= 10;
  } while (v);
  while (n) putRaw(d[--n]);
}

// ---- buffered line reader over one In/ or Out/ file ----
static char chunk[CHUNK];
static char line[LINE_CAP + 1];
static int32_t chunkAt, chunkLen, readPos, fromOut;
static const char* readName;
static int32_t readNameLen;
static void readOpen(const char* name, int32_t len, int32_t out_) {
  readName = name;
  readNameLen = len;
  fromOut = out_;
  chunkAt = chunkLen = readPos = 0;
}
static int32_t byteAt(int32_t pos) {  // -1 at the end
  if (pos < chunkAt || pos >= chunkAt + chunkLen) {
    chunkAt = pos;
    chunkLen = fromOut ? ttl_out_read(readName, readNameLen, pos, chunk, CHUNK)
                       : ttl_in_read(readName, readNameLen, pos, chunk, CHUNK);
    if (chunkLen <= 0) {
      chunkLen = 0;
      return -1;
    }
  }
  return (unsigned char)chunk[pos - chunkAt];
}
// The next line into `line` (no '\r'/'\n', cut at LINE_CAP); -1 at the end, else its length.
static int32_t nextLine(void) {
  int32_t n = 0;
  int32_t c = byteAt(readPos);
  if (c < 0) return -1;
  while (c >= 0 && c != '\n') {
    if (c != '\r' && n < LINE_CAP) line[n++] = (char)c;
    c = byteAt(++readPos);
  }
  if (c == '\n') ++readPos;
  line[n] = 0;
  return n;
}

// ---- the portal's news list: id, source, section, size, title[, lang[, "<sourceId>:<code>"]] ----
typedef struct {
  const char* f[7];
  int32_t n[7];
  int32_t count;
} Row;
static Row row;
static int32_t splitRow(int32_t len) {
  if (len <= 0 || line[0] == '#') return 0;
  row.count = 0;
  int32_t start = 0;
  for (int32_t i = 0; i <= len && row.count < 7; ++i) {
    if (i == len || line[i] == '\t') {
      row.f[row.count] = line + start;
      row.n[row.count++] = i - start;
      start = i + 1;
    }
  }
  for (int32_t k = row.count; k < 7; ++k) row.n[k] = 0;
  return row.count >= 5 && row.n[0] > 0;
}
static int32_t safeId(const char* s, int32_t n, int32_t max) {
  if (n <= 0 || n > max) return 0;
  for (int32_t i = 0; i < n; ++i) {
    const char c = s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
  }
  return 1;
}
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

// ---- the newspaper headline ----
// Letters in one space-free word, or -1 when it has a digit. Tamil signs that join the letter before
// them (U+0B82, U+0BBE..U+0BCD, U+0BD7) and quotes/dashes (U+2010..U+206F) are not counted.
static int32_t letters(const char* w, int32_t n) {
  int32_t count = 0;
  for (int32_t i = 0; i < n;) {
    const unsigned char b0 = (unsigned char)w[i];
    if (b0 < 0x80) {
      if (b0 >= '0' && b0 <= '9') return -1;
      if ((b0 >= 'a' && b0 <= 'z') || (b0 >= 'A' && b0 <= 'Z')) ++count;
      ++i;
      continue;
    }
    const int32_t len = b0 >= 0xF0 ? 4 : b0 >= 0xE0 ? 3 : 2;
    uint32_t cp = 0;
    if (len == 3 && i + 2 < n)
      cp = ((b0 & 0x0Fu) << 12) | (((unsigned char)w[i + 1] & 0x3Fu) << 6) | ((unsigned char)w[i + 2] & 0x3Fu);
    const int32_t joins = cp == 0x0B82 || (cp >= 0x0BBE && cp <= 0x0BCD) || cp == 0x0BD7;
    const int32_t quote = cp >= 0x2010 && cp <= 0x206F;
    if (!joins && !quote) ++count;
    i += len;
  }
  return count;
}
static void putTrimmed(const char* s, int32_t n) {
  while (n > 0 && *s == ' ') ++s, --n;
  while (n > 0 && s[n - 1] == ' ') --n;
  put(s, n);
}
// Writes "<before>\t<big>\t<after>" for one title.
static void putHeadline(const char* t, int32_t n) {
  enum { MAX_WORDS = 64 };
  int32_t start[MAX_WORDS], size[MAX_WORDS], count[MAX_WORDS];
  int32_t words = 0, picks = 0;
  for (int32_t s = 0; s < n && words < MAX_WORDS;) {
    int32_t e = s;
    while (e < n && t[e] != ' ') ++e;
    if (e > s) {
      const int32_t l = letters(t + s, e - s);
      if (l > 0) {
        start[words] = s;
        size[words] = e - s;
        count[words++] = l;
        if (l >= 3 && l <= 4) ++picks;
      }
    }
    s = e + 1;
  }
  if (words == 0) {
    putTrimmed(t, n);
    putz("\t\t");
    return;
  }
  int32_t chosen = 0;
  if (picks == 0) {
    for (int32_t i = 1; i < words; ++i)
      if (count[i] < count[chosen]) chosen = i;
  } else {
    int32_t want = (int32_t)(fnv(t, n) % (uint32_t)picks);
    for (int32_t i = 0; i < words; ++i) {
      if (count[i] < 3 || count[i] > 4) continue;
      if (want-- == 0) {
        chosen = i;
        break;
      }
    }
  }
  putTrimmed(t, start[chosen]);
  putRaw('\t');
  put(t + start[chosen], size[chosen]);
  putRaw('\t');
  putTrimmed(t + start[chosen] + size[chosen], n - start[chosen] - size[chosen]);
}
static void putArticleFile(void) {
  putz("news-");
  put(row.f[0], row.n[0]);
  putz(".epub");
}
static void putPercent(const char* s, int32_t n) {
  static const char hex[] = "0123456789ABCDEF";
  for (int32_t i = 0; i < n; ++i) {
    const unsigned char c = (unsigned char)s[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
        c == '.' || c == '~') {
      putRaw((char)c);
    } else {
      putRaw('%');
      putRaw(hex[c >> 4]);
      putRaw(hex[c & 15]);
    }
  }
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
    putz("G\t/api/device/news/");
    putPercent(row.f[0], row.n[0]);
    putRaw('\t');
    putArticleFile();
    putRaw('\t');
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
    putz("\t0\t");
    putNum(LOGO_MAX_BYTES);
    putz("\tb\n");
  }
  putz("P\tnews-\nP\tlogo-\n");
  outFlush();
  return outFailed ? 0 : TTL_FETCH_RUN;
}

// The result word of one queued file in Out/_fetched.tsv; 0 when it is not listed.
static int32_t resultIs(const char* name, int32_t n, const char* word) {
  readOpen(RESULTS, 1);
  int32_t len;
  while ((len = nextLine()) >= 0) {
    if (len > n && line[n] == '\t' && same(line, n, name, n)) return same(line + n + 1, len - n - 1, word, slen(word));
  }
  return 0;
}

static void logPair(const char* a, const char* b, int32_t bn) {
  char text[96];
  int32_t n = 0;
  for (int32_t i = 0; a[i] && n < 95; ++i) text[n++] = a[i];
  for (int32_t i = 0; i < bn && n < 95; ++i) text[n++] = b[i];
  ttl_sync_log(text, n);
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

// Tamil anywhere in the file readOpen() points at (lang "ta" or Tamil letters).
static int32_t openHasTamil(void) {
  int32_t len;
  while ((len = nextLine()) >= 0) {
    for (int32_t i = 0; i + 2 < len; ++i) {
      const unsigned char b0 = (unsigned char)line[i], b1 = (unsigned char)line[i + 1];
      if (b0 == 0xE0 && (b1 == 0xAE || b1 == 0xAF)) return 1;
    }
    if (len >= 3 && line[len - 3] == '\t' && line[len - 2] == 't' && line[len - 1] == 'a') return 1;
  }
  return 0;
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
  if (stage == 2 && status != TTL_FETCH_FAILED) writeIndex(status == TTL_FETCH_COMPLETE);
  return 0;
}

// ---- the list (unchanged from 1.x: the firmware list view, the app keeps the cursor) ----
static int32_t advance;  // 1: an article was finished since the last run, step to the next one once
static int32_t stamped;  // 1: this run already stored the read-list size

static int32_t readStamp(void) {
  const int32_t size = ttl_out_size(READ_LIST);
  return size < 0 ? 0 : size;
}

static void saveCursor(void) {
  ttl_store_set(TTL_STR("src"), ttl_view_get(TTL_VIEW_SOURCE));
  ttl_store_set(TTL_STR("row"), ttl_view_get(TTL_VIEW_ROW));
}

TTL_EXPORT(tta_init) void tta_init(void) {
  // A run that ran out of heap before stage 2 leaves the list stale: rebuild it here, on a fresh heap.
  const int32_t feedSize = ttl_in_size(TTL_STR("feed.tsv"));
  // Rebuild when the feed changed, ixf is missing (store lost) or the list file is missing or empty.
  if (feedSize >= 0 && (ttl_store_get(TTL_STR("ixf"), -1) != feedSize || ttl_out_size(INDEX) <= 0)) writeIndex(1);
  advance = readStamp() > ttl_store_get(TTL_STR("rs"), 0x7fffffff);  // first run: nothing to advance
  const int32_t source = ttl_store_get(TTL_STR("src"), 0), at = ttl_store_get(TTL_STR("row"), 0);
  ttl_view_open(INDEX, source, at);  // the list lives in Out/_index.tsv only (no 1.x fallback)
}

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  const int32_t isLong = kind == TTL_LONG;
  switch (id) {
    case TTL_BTN_CONFIRM:  // long press, or any press on an empty list: Deliver Now
      if (isLong || ttl_view_get(TTL_VIEW_ARTICLES) <= 0) {
        ttl_view_refresh();
      } else {
        ttl_view_doc();
      }
      return;
    case TTL_BTN_LEFT:
    case TTL_BTN_RIGHT:
      ttl_view_nav(isLong ? TTL_VIEW_LONG_STEP : TTL_VIEW_STEP, id == TTL_BTN_LEFT ? -1 : 1);
      break;
    case TTL_BTN_UP:
    case TTL_BTN_DOWN:
      ttl_view_nav(isLong ? TTL_VIEW_SECTION_HOP : TTL_VIEW_STEP, id == TTL_BTN_UP ? -1 : 1);
      break;
    default:
      return;
  }
  saveCursor();
}

static void drawEmpty(void) {
  static const char* const text[] = {"No news yet.", "Pair in TTL Sync, then", "press Deliver."};
  const int32_t top = ttl_ui_size(TTL_HEIGHT) / 2 - 60;
  for (int32_t i = 0; i < 3; ++i) ttl_ui_text(24, top + i * 36, text[i], slen(text[i]));
}

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  if (advance) {  // the list is loaded by now (the host serves view_open before drawing)
    advance = 0;
    ttl_view_nav(TTL_VIEW_NEXT_UNREAD, 1);
    saveCursor();
  }
  if (!stamped) {  // once, after the host pruned the list, so a shrink never counts as reading
    stamped = 1;
    ttl_store_set(TTL_STR("rs"), readStamp());
  }
  ttl_ui_clear();
  ttl_ui_header(TTL_STR("Newspaper"));
  if (ttl_view_get(TTL_VIEW_ARTICLES) > 0) {
    ttl_view_show();
    ttl_ui_hints(TTL_STR("Back\nOpen\nUp\nDown"));
  } else {
    drawEmpty();
    ttl_ui_hints(TTL_STR("Back\nDeliver\n\n"));
  }
}
