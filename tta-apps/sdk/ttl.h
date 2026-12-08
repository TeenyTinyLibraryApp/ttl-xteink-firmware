// Teeny Tiny Apps SDK, host API v2 (module "ttl"; v1 calls first, v2 "view_*" last). Header for apps built with clang
// --target=wasm32. Every call takes and returns i32; strings are (pointer, length) in the app's own memory.
#pragma once
#include <stdint.h>

#define TTL_IMPORT(name) __attribute__((import_module("ttl"), import_name(#name)))
#define TTL_EXPORT(name) __attribute__((export_name(#name)))

enum { TTL_BTN_CONFIRM = 1, TTL_BTN_LEFT = 2, TTL_BTN_RIGHT = 3, TTL_BTN_UP = 4, TTL_BTN_DOWN = 5 };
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
// Core 3: Deliver Now for the app's feed (News only). Served after the call returns; the device
// restarts into the app when it is done. -1 when this app has no feed.
TTL_IMPORT(view_refresh) int32_t ttl_view_refresh(void);

#define TTL_STR(s) (s), (int32_t)(sizeof(s) - 1)
