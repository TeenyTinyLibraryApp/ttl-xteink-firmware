// News: Teeny Tiny Apps news reader (host API v2). The article list (sources, sections, read badges,
// pages, wrap, fonts) and its drawing are the firmware's; this app maps buttons to view calls, keeps the
// cursor, moves on after an article was finished, and explains an empty list. Confirm opens the
// article in the normal reader; the firmware marks it read at its end (Out/read.txt). Long-press
// Confirm (or Confirm on an empty list) runs Deliver Now (view_refresh, core 3).
#include "../sdk/ttl.h"

#define READ_LIST TTL_STR("read.txt")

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
  advance = readStamp() > ttl_store_get(TTL_STR("rs"), 0x7fffffff);  // first run: nothing to advance
  ttl_view_open(TTL_STR("news-index.tsv"), ttl_store_get(TTL_STR("src"), 0), ttl_store_get(TTL_STR("row"), 0));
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
  static const char* const lines[] = {"No news yet.", "Pair in TTL Sync, then", "press Deliver."};
  const int32_t top = ttl_ui_size(TTL_HEIGHT) / 2 - 60;
  for (int32_t i = 0; i < 3; ++i) {
    int32_t n = 0;
    while (lines[i][n]) ++n;
    ttl_ui_text(24, top + i * 36, lines[i], n);
  }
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
