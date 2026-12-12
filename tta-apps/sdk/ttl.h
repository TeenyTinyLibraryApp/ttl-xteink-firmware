// Teeny Tiny Apps SDK, host API v4 (module "ttl"; v1 calls first, then v2 "view_*", then v3). Header for apps
// built with clang --target=wasm32. Every call takes and returns i32; strings are (pointer, length) in the
// app's own memory.
#pragma once
#include <stdint.h>

#define TTL_IMPORT(name) __attribute__((import_module("ttl"), import_name(#name)))
#define TTL_EXPORT(name) __attribute__((export_name(#name)))

// TTL_BTN_BACK (core 8): only with manifest "back": "app"; a short Back, the app goes up one level and calls
// ttl_exit() at its top screen. A long Back always goes Home.
enum { TTL_BTN_CONFIRM = 1, TTL_BTN_LEFT = 2, TTL_BTN_RIGHT = 3, TTL_BTN_UP = 4, TTL_BTN_DOWN = 5, TTL_BTN_BACK = 6 };
enum { TTL_PRESS = 0, TTL_LONG = 1 };
enum { TTL_WIDTH = 0, TTL_HEIGHT = 1 };

TTL_IMPORT(ui_clear) int32_t ttl_ui_clear(void);
TTL_IMPORT(ui_header) int32_t ttl_ui_header(const char* text, int32_t len);
TTL_IMPORT(ui_text) int32_t ttl_ui_text(int32_t x, int32_t y, const char* text, int32_t len);
TTL_IMPORT(ui_bigtext) int32_t ttl_ui_bigtext(int32_t baseline, const char* text, int32_t len);
// Up to four button labels separated by '\n' (Back, Confirm, Left, Right order).
TTL_IMPORT(ui_hints) int32_t ttl_ui_hints(const char* labels, int32_t len);
TTL_IMPORT(ui_size) int32_t ttl_ui_size(int32_t which);
TTL_IMPORT(store_get) int32_t ttl_store_get(const char* key, int32_t len, int32_t fallback);
TTL_IMPORT(store_set) int32_t ttl_store_set(const char* key, int32_t len, int32_t value);
TTL_IMPORT(now_ms) int32_t ttl_now_ms(void);
TTL_IMPORT(log) int32_t ttl_log(const char* text, int32_t len);
TTL_IMPORT(exit) int32_t ttl_exit(void);
// Files in the app's own folder only; names are [A-Za-z0-9._-]{1,48}. -1 = missing, bad name or quota.
// In/ is read-only (permission "in.read"); Out/ is read/write (permission "out.write"; <= 64 KB a file, <= 8 files).
TTL_IMPORT(in_size) int32_t ttl_in_size(const char* name, int32_t len);
TTL_IMPORT(in_read) int32_t ttl_in_read(const char* name, int32_t len, int32_t offset, void* buf, int32_t size);
TTL_IMPORT(out_size) int32_t ttl_out_size(const char* name, int32_t len);
TTL_IMPORT(out_read) int32_t ttl_out_read(const char* name, int32_t len, int32_t offset, void* buf, int32_t size);
TTL_IMPORT(out_write)
int32_t ttl_out_write(const char* name, int32_t len, const void* data, int32_t size, int32_t append);
TTL_IMPORT(out_remove) int32_t ttl_out_remove(const char* name, int32_t len);

// Host API v2 (manifest "abi": 2, "minCore": 2, permission "view"): a firmware-drawn article list.
// The firmware owns the list and draws it; the app holds only cursor integers (kept with store_*).
// view_open and view_doc are served right after the app's call returns (SD work never counts
// against the call budget); view_show records where the list goes between header and hints.
enum { TTL_VIEW_STEP = 0, TTL_VIEW_LONG_STEP = 1, TTL_VIEW_SECTION_HOP = 2, TTL_VIEW_NEXT_UNREAD = 3 };
enum { TTL_VIEW_ARTICLES = 0, TTL_VIEW_SOURCE = 1, TTL_VIEW_SOURCES = 2, TTL_VIEW_ROW = 3 };
// Loads In/<index> (TSV: filename, source, section, title[, lang]) and restores the cursor
// (source number, row number; out of range = first article).
TTL_IMPORT(view_open) int32_t ttl_view_open(const char* index, int32_t len, int32_t source, int32_t row);
// direction: -1 or +1. STEP = next/previous article in the page, LONG_STEP = page then source,
// NEXT_UNREAD (core 4) = the next unread article in list order, any source (direction ignored).
TTL_IMPORT(view_nav) int32_t ttl_view_nav(int32_t kind, int32_t direction);
TTL_IMPORT(view_get) int32_t ttl_view_get(int32_t which);
// Opens the focused article's In/ file in the normal reader; Back returns to the app. Reaching
// the end marks the article read (Out/read.txt, written by the firmware).
TTL_IMPORT(view_doc) int32_t ttl_view_doc(void);
TTL_IMPORT(view_show) int32_t ttl_view_show(void);
// Core 3: Deliver Now for the app's feed. Core 6: any app with "net.fetch" (a fetch run, host API v4).
// Served after the call returns; the device restarts into the app when it is done. -1 = no feed.
TTL_IMPORT(view_refresh) int32_t ttl_view_refresh(void);

// Host API v3 (manifest "abi": 3, "minCore": 5). Counters kept by the firmware even while no app runs.
// Permission "stats": stat_get(kind, days_ago 0..63); -1 = bad arguments. The firmware also keeps
// Out/stats.tsv for the portal (one line per day: date, pages, articles, opened, finished, minutes, syncs).
enum {
  TTL_STAT_PAGES = 0,
  TTL_STAT_ARTICLES = 1,
  TTL_STAT_OPENED = 2,
  TTL_STAT_FINISHED = 3,
  TTL_STAT_MINUTES = 4,
  TTL_STAT_SYNCS = 5
};
TTL_IMPORT(stat_get) int32_t ttl_stat_get(int32_t kind, int32_t days_ago);
// Permission "clock": local time; -1 while the clock is unknown (before the first sync).
enum { TTL_TIME_DAYS = 0, TTL_TIME_MINUTE = 1, TTL_TIME_WEEKDAY = 2, TTL_TIME_YMD = 3, TTL_TIME_EPOCH = 4 };
TTL_IMPORT(time_now) int32_t ttl_time_now(int32_t which);
// Permission "ui": the app's tile badge ("News (5)" on Home / Apps). Shown on the day it was set, or until
// changed with manifest "badge": "count" (core 7). 0 clears it. Works in tta_on_fetch too.
TTL_IMPORT(badge_set) int32_t ttl_badge_set(int32_t value);
// Permission "ui": rows view, drawn by the firmware (<= 24 rows, text <= 48 bytes each). Up/Left and
// Down/Right move the focus before tta_on_button runs; read it with rows_get(TTL_ROWS_FOCUS).
enum { TTL_ROW_TEXT = 0, TTL_ROW_CHECK = 1, TTL_ROW_COUNTER = 2, TTL_ROW_PROGRESS = 3, TTL_ROW_HEADER = 4 };
enum { TTL_ROWS_FOCUS = 0, TTL_ROWS_COUNT = 1 };
TTL_IMPORT(rows_clear) int32_t ttl_rows_clear(void);
// a: checked (0/1) or value; b: target / max. Returns the row index or -1.
TTL_IMPORT(rows_add) int32_t ttl_rows_add(int32_t type, int32_t a, int32_t b, const char* text, int32_t len);
TTL_IMPORT(rows_set) int32_t ttl_rows_set(int32_t index, int32_t a, int32_t b);
TTL_IMPORT(rows_get) int32_t ttl_rows_get(int32_t which);
TTL_IMPORT(rows_show) int32_t ttl_rows_show(void);
// Generic In/Out sync: In/ files set on the portal arrive at TTL Sync; changed Out/ files go up.
// Out/ files named "_..." (core 6) stay on the device: never uploaded.

// Host API v4 (manifest "abi": 4, "minCore": 6).
// sync_log: one line (<= 160 bytes) in the TTL sync log, e.g. what a fetch run found.
TTL_IMPORT(sync_log) int32_t ttl_sync_log(const char* text, int32_t len);
// Permission "net.fetch": fetch runs. Deliver Now (view_refresh, or Home) calls the app's export
//   int32_t tta_on_fetch(int32_t stage, int32_t status)
// with no screen: stage 0 before Wi-Fi, then 1, 2, 3 after each queue ran (TLS closed). The app writes
// Out/_fetch.tsv and returns TTL_FETCH_RUN to run it (stage 0 may add TTL_FETCH_TAMIL << 8 to preload
// the Tamil font for the cards), or 0 when done. Queue lines (tab-separated):
//   G <portal path "/api/..."> <In name> <expected bytes|0> <max bytes|0 = 512 KB> <flags: - a b>
//     [<caption> <logo In name> <lang> <before> <big> <after>]   (a = always replace, b = must be BMP)
//   P <In prefix>  after a complete queue, In/ files with this prefix that no G line names are deleted
//   T <heading>    the card screen's header
// Files stream to In/ through a .tmp file (never in RAM); Out/_fetched.tsv gets "<name>\t<result>"
// (ok, skip, too big, error, low memory, cancelled, unauthorized). A G line with text shows the card.
enum { TTL_FETCH_COMPLETE = 0, TTL_FETCH_LOW_MEMORY = 1, TTL_FETCH_CANCELLED = 2, TTL_FETCH_FAILED = 3 };
enum { TTL_FETCH_RUN = 1, TTL_FETCH_TAMIL = 1 };

#define TTL_STR(s) (s), (int32_t)(sizeof(s) - 1)
