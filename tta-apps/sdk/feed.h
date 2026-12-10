// Shared helpers for Teeny Tiny Apps that read portal TSV lists and write fetch queues (News, Blogs).
// Header-only, no libc: string helpers, one buffered Out/ writer, one buffered In/ or Out/ line reader,
// a tab-split row, the fetch-card headline, URL escaping, the fetch result lookup and the Tamil check.
// Define FEED_FIELDS / FEED_MIN_FIELDS before including to size the row (default 7 / 5).
#pragma once
#include "ttl.h"

#ifndef FEED_FIELDS
#define FEED_FIELDS 7
#endif
#ifndef FEED_MIN_FIELDS
#define FEED_MIN_FIELDS 5
#endif
#define FEED_FN static __attribute__((unused))

enum { LINE_CAP = 1024, CHUNK = 1024, OUT_CAP = 2048 };

// ---- small string helpers (no libc) ----
FEED_FN int32_t slen(const char* s) {
  int32_t n = 0;
  while (s[n]) ++n;
  return n;
}
FEED_FN int32_t same(const char* a, int32_t an, const char* b, int32_t bn) {
  if (an != bn) return 0;
  for (int32_t i = 0; i < an; ++i)
    if (a[i] != b[i]) return 0;
  return 1;
}
FEED_FN uint32_t fnv(const char* s, int32_t n) {
  uint32_t h = 2166136261u;
  for (int32_t i = 0; i < n; ++i) h = (h ^ (unsigned char)s[i]) * 16777619u;
  return h;
}

// ---- buffered output to one Out/ file ----
static char out[OUT_CAP];
static int32_t outLen, outFailed, outAppend;
static const char* outName;
static int32_t outNameLen;
FEED_FN void outOpen(const char* name, int32_t len) {
  outName = name;
  outNameLen = len;
  outLen = outFailed = outAppend = 0;
}
FEED_FN void outFlush(void) {
  if (outLen == 0 && outAppend) return;
  if (ttl_out_write(outName, outNameLen, out, outLen, outAppend) < 0) outFailed = 1;
  outAppend = 1;
  outLen = 0;
}
FEED_FN void put(const char* s, int32_t n) {
  for (int32_t i = 0; i < n; ++i) {
    if (outLen == OUT_CAP) outFlush();
    const char c = s[i];
    out[outLen++] = (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;  // fields never break the TSV
  }
}
FEED_FN void putRaw(char c) {
  if (outLen == OUT_CAP) outFlush();
  out[outLen++] = c;
}
// Literals only: their tabs and newlines are the TSV structure.
FEED_FN void putz(const char* s) {
  while (*s) putRaw(*s++);
}
FEED_FN void putNum(uint32_t v) {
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
FEED_FN void readOpen(const char* name, int32_t len, int32_t out_) {
  readName = name;
  readNameLen = len;
  fromOut = out_;
  chunkAt = chunkLen = readPos = 0;
}
FEED_FN int32_t byteAt(int32_t pos) {  // -1 at the end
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
FEED_FN int32_t nextLine(void) {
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

// ---- one tab-separated row of the line just read (# lines and short rows are skipped) ----
typedef struct {
  const char* f[FEED_FIELDS];
  int32_t n[FEED_FIELDS];
  int32_t count;
} Row;
static Row row;
FEED_FN int32_t splitRow(int32_t len) {
  if (len <= 0 || line[0] == '#') return 0;
  row.count = 0;
  int32_t start = 0;
  for (int32_t i = 0; i <= len && row.count < FEED_FIELDS; ++i) {
    if (i == len || line[i] == '\t') {
      row.f[row.count] = line + start;
      row.n[row.count++] = i - start;
      start = i + 1;
    }
  }
  for (int32_t k = row.count; k < FEED_FIELDS; ++k) row.n[k] = 0;
  return row.count >= FEED_MIN_FIELDS && row.n[0] > 0;
}
FEED_FN int32_t safeId(const char* s, int32_t n, int32_t max) {
  if (n <= 0 || n > max) return 0;
  for (int32_t i = 0; i < n; ++i) {
    const char c = s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
  }
  return 1;
}

// ---- the newspaper headline ----
// Letters in one space-free word, or -1 when it has a digit. Tamil signs that join the letter before
// them (U+0B82, U+0BBE..U+0BCD, U+0BD7) and quotes/dashes (U+2010..U+206F) are not counted.
FEED_FN int32_t letters(const char* w, int32_t n) {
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
FEED_FN void putTrimmed(const char* s, int32_t n) {
  while (n > 0 && *s == ' ') ++s, --n;
  while (n > 0 && s[n - 1] == ' ') --n;
  put(s, n);
}
// Writes "<before>\t<big>\t<after>" for one title.
FEED_FN void putHeadline(const char* t, int32_t n) {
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

FEED_FN void putPercent(const char* s, int32_t n) {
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

// The result word of one queued file in Out/_fetched.tsv; 0 when it is not listed.
FEED_FN int32_t resultIs(const char* name, int32_t n, const char* word) {
  readOpen(TTL_STR("_fetched.tsv"), 1);
  int32_t len;
  while ((len = nextLine()) >= 0) {
    if (len > n && line[n] == '\t' && same(line, n, name, n)) return same(line + n + 1, len - n - 1, word, slen(word));
  }
  return 0;
}

FEED_FN void logPair(const char* a, const char* b, int32_t bn) {
  char text[96];
  int32_t n = 0;
  for (int32_t i = 0; a[i] && n < 95; ++i) text[n++] = a[i];
  for (int32_t i = 0; i < bn && n < 95; ++i) text[n++] = b[i];
  ttl_sync_log(text, n);
}

// Tamil anywhere in the file readOpen() points at (lang "ta" or Tamil letters).
FEED_FN int32_t openHasTamil(void) {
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
