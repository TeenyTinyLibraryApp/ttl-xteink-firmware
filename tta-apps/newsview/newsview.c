// News view: Teeny Tiny Apps test app for the firmware list view (host API v2). The article list
// (sources, sections, read badges, pages) and its drawing are the firmware's; this app only maps
// buttons to view calls and keeps the cursor. Confirm opens the article in the normal reader.
#include "../sdk/ttl.h"

static void saveCursor(void) {
  ttl_store_set(TTL_STR("src"), ttl_view_get(TTL_VIEW_SOURCE));
  ttl_store_set(TTL_STR("row"), ttl_view_get(TTL_VIEW_ROW));
}

TTL_EXPORT(tta_init) void tta_init(void) {
  ttl_view_open(TTL_STR("news-index.tsv"), ttl_store_get(TTL_STR("src"), 0), ttl_store_get(TTL_STR("row"), 0));
}

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  const int32_t isLong = kind == TTL_LONG;
  switch (id) {
    case TTL_BTN_CONFIRM:
      ttl_view_doc();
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

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  ttl_ui_clear();
  ttl_ui_header(TTL_STR("Newspaper"));
  ttl_view_show();
  ttl_ui_hints(TTL_STR("Back\nOpen\nUp\nDown"));
}
