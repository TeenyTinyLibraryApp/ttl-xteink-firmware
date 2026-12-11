// Lab: Teeny Tiny Apps host API v3 test app. Shows today's engine counters and the clock in the rows
// view, a checklist from In/list.txt (set on the portal), and appends ticks to Out/done.txt. The Home
// badge shows how many items are left today.
#include "../sdk/ttl.h"

#define MAX_ITEMS 8

static char list[384];
static int32_t itemStart[MAX_ITEMS];
static int32_t itemLen[MAX_ITEMS];
static int32_t items;
static int32_t firstItemRow;
static uint32_t done;  // bit per item, for store day "day"

static int32_t num(int32_t v, char* out) {
  char tmp[11];
  int32_t n = 0;
  uint32_t u = v < 0 ? 0u : (uint32_t)v;
  do {
    tmp[n++] = (char)('0' + u % 10u);
    u /= 10u;
  } while (u != 0u);
  for (int32_t i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
  return n;
}

static int32_t left(void) {
  int32_t n = 0;
  for (int32_t i = 0; i < items; ++i) n += (done >> i & 1u) ? 0 : 1;
  return n;
}

static void loadList(void) {
  int32_t size = ttl_in_read(TTL_STR("list.txt"), 0, list, (int32_t)sizeof(list));
  items = 0;
  for (int32_t i = 0, start = 0; size > 0 && i <= size && items < MAX_ITEMS; ++i) {
    if (i == size || list[i] == '\n') {
      if (i > start) {
        itemStart[items] = start;
        itemLen[items] = i - start > 40 ? 40 : i - start;
        ++items;
      }
      start = i + 1;
    }
  }
}

TTL_EXPORT(tta_init) void tta_init(void) {
  loadList();
  const int32_t today = ttl_time_now(TTL_TIME_DAYS);
  done = ttl_store_get(TTL_STR("day"), -1) == today ? (uint32_t)ttl_store_get(TTL_STR("done"), 0) : 0u;
  ttl_rows_clear();
  ttl_rows_add(TTL_ROW_HEADER, 0, 0, TTL_STR("Today"));
  ttl_rows_add(TTL_ROW_COUNTER, ttl_stat_get(TTL_STAT_PAGES, 0), 0, TTL_STR("Pages read"));
  ttl_rows_add(TTL_ROW_COUNTER, ttl_stat_get(TTL_STAT_ARTICLES, 0), 0, TTL_STR("Articles read"));
  ttl_rows_add(TTL_ROW_COUNTER, ttl_stat_get(TTL_STAT_MINUTES, 0), 0, TTL_STR("Minutes read"));
  ttl_rows_add(TTL_ROW_COUNTER, ttl_stat_get(TTL_STAT_FINISHED, 0), 0, TTL_STR("Books finished"));
  ttl_rows_add(TTL_ROW_PROGRESS, ttl_stat_get(TTL_STAT_PAGES, 0), 20, TTL_STR("Goal"));
  char when[24] = "Clock not set";
  int32_t n = 13;
  const int32_t ymd = ttl_time_now(TTL_TIME_YMD);
  if (ymd > 0) {
    const int32_t minute = ttl_time_now(TTL_TIME_MINUTE);
    n = num(ymd, when);
    when[n++] = ' ';
    when[n++] = (char)('0' + minute / 600);
    when[n++] = (char)('0' + minute / 60 % 10);
    when[n++] = ':';
    when[n++] = (char)('0' + minute % 60 / 10);
    when[n++] = (char)('0' + minute % 10);
  }
  ttl_rows_add(TTL_ROW_TEXT, 0, 0, when, n);
  ttl_rows_add(TTL_ROW_HEADER, 0, 0, items ? "List" : "No list yet", items ? 4 : 11);
  firstItemRow = ttl_rows_get(TTL_ROWS_COUNT);
  for (int32_t i = 0; i < items; ++i)
    ttl_rows_add(TTL_ROW_CHECK, (int32_t)(done >> i & 1u), 0, list + itemStart[i], itemLen[i]);
}

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  (void)kind;
  const int32_t item = ttl_rows_get(TTL_ROWS_FOCUS) - firstItemRow;
  if (id != TTL_BTN_CONFIRM || item < 0 || item >= items) return;
  done ^= 1u << item;
  ttl_rows_set(firstItemRow + item, (int32_t)(done >> item & 1u), 0);
  ttl_store_set(TTL_STR("day"), ttl_time_now(TTL_TIME_DAYS));
  ttl_store_set(TTL_STR("done"), (int32_t)done);
  char line[16];
  int32_t n = num(ttl_time_now(TTL_TIME_YMD), line);
  line[n++] = '\t';
  n += num(item, line + n);
  line[n++] = (done >> item & 1u) ? '+' : '-';
  line[n++] = '\n';
  ttl_out_write(TTL_STR("done.txt"), line, n, 1);
}

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  ttl_ui_clear();
  ttl_ui_header(TTL_STR("Lab"));
  ttl_rows_show();
  ttl_ui_hints(TTL_STR("Back\nTick\nUp\nDown"));
}

TTL_EXPORT(tta_on_exit) void tta_on_exit(void) { ttl_badge_set(left()); }
