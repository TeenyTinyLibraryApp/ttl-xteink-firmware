// Click: Teeny Tiny Apps test app #1 (T1 spike). Confirm adds 1, a long Confirm or Left clears.
// Back is handled by the host (it calls tta_on_exit, then returns to Home). The host saves values.
#include "../sdk/ttl.h"

#define MAX_COUNT 99999u

static uint32_t count;

static int32_t format(uint32_t value, char* out) {
  char tmp[10];
  int32_t n = 0;
  do {
    tmp[n++] = (char)('0' + value % 10u);
    value /= 10u;
  } while (value != 0u);
  for (int32_t i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
  return n;
}

static void setCount(uint32_t value) {
  count = value;
  ttl_store_set(TTL_STR("click"), (int32_t)count);
}

TTL_EXPORT(tta_init) void tta_init(void) {
  const uint32_t stored = (uint32_t)ttl_store_get(TTL_STR("click"), 0);
  count = stored > MAX_COUNT ? 0u : stored;
}

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  if (id == TTL_BTN_CONFIRM)
    setCount(kind == TTL_LONG || count >= MAX_COUNT ? 0u : count + 1u);
  else if (id == TTL_BTN_LEFT)
    setCount(0u);
}

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  char text[10];
  ttl_ui_clear();
  ttl_ui_header(TTL_STR("Click (TTA)"));
  ttl_ui_bigtext(ttl_ui_size(TTL_HEIGHT) / 2 + 50, text, format(count, text));
  ttl_ui_hints(TTL_STR("Back\n+1\nClear\n"));
}
