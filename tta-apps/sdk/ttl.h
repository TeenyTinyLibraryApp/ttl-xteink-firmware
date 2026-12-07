// Teeny Tiny Apps SDK, host API v1 (T3) (module "ttl"). Header for apps built with clang --target=wasm32.
// Every call takes and returns i32; strings are (pointer, length) in the app's own memory.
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

#define TTL_STR(s) (s), (int32_t)(sizeof(s) - 1)
