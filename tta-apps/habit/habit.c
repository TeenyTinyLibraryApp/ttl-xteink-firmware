// Teeny Tiny Habit (TTH): today's habits from In/habits.tsv, which the portal writes
// ("id<TAB>m|p|a<TAB>goal<TAB>name" lines). Tick habits (m) toggle with Select and are kept in
// Out/done.tsv ("YYYY-MM-DD<TAB>id" lines, last 7 days). Page (p) and article (a) habits fill from
// the engine counters; the portal reads their history from the engine's Out/stats.tsv. The Home badge
// shows how many habits are left today.
#include "../sdk/ttl.h"

#define MAX_HABITS 12
#define MAX_NAME 24
#define KEEP_DAYS 7
#define DATE_LEN 10

typedef struct {
  int32_t id;
  int32_t goal;
  int32_t nameAt;
  int32_t nameLen;
  char kind;
} Habit;

static char list[768];  // In/habits.tsv
static char buf[2048];  // Out/done.tsv while loading and rewriting it
static Habit habits[MAX_HABITS];
static int32_t count;
static int32_t firstRow;
static uint32_t ticked;  // bit per habit: tick habit done today
static char today[DATE_LEN];
static int32_t hasDate;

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

// Digits at text[*at] up to a tab or the line end; *at moves past the tab.
static int32_t field(const char* text, int32_t end, int32_t* at) {
  int32_t v = 0;
  while (*at < end && text[*at] >= '0' && text[*at] <= '9') v = v * 10 + (text[(*at)++] - '0');
  while (*at < end && text[*at] != '\t') ++*at;
  ++*at;
  return v;
}

static int32_t sameDate(const char* a, const char* b) {
  for (int32_t i = 0; i < DATE_LEN; ++i) {
    if (a[i] != b[i]) return 0;
  }
  return 1;
}

static int32_t progress(const Habit* h) { return ttl_stat_get(h->kind == 'p' ? TTL_STAT_PAGES : TTL_STAT_ARTICLES, 0); }

static int32_t isDone(int32_t i) {
  return habits[i].kind == 'm' ? (int32_t)(ticked >> i & 1u) : progress(&habits[i]) >= habits[i].goal;
}

static int32_t left(void) {
  int32_t n = 0;
  for (int32_t i = 0; i < count; ++i) n += isDone(i) ? 0 : 1;
  return n;
}

static void loadHabits(void) {
  const int32_t size = ttl_in_read(TTL_STR("habits.tsv"), 0, list, (int32_t)sizeof(list));
  count = 0;
  for (int32_t start = 0; start < size && count < MAX_HABITS;) {
    int32_t end = start;
    while (end < size && list[end] != '\n') ++end;
    Habit* h = &habits[count];
    int32_t at = start;
    h->id = field(list, end, &at);
    h->kind = at < end ? list[at] : 0;
    at += 2;
    h->goal = field(list, end, &at);
    h->nameAt = at;
    h->nameLen = end - at > MAX_NAME ? MAX_NAME : end - at;
    if ((h->kind == 'm' || h->kind == 'p' || h->kind == 'a') && h->nameLen > 0 && h->goal > 0) ++count;
    start = end + 1;
  }
}

static int32_t readDone(void) {
  const int32_t size = ttl_out_read(TTL_STR("done.tsv"), 0, buf, (int32_t)sizeof(buf));
  return size > 0 ? size : 0;
}

static int32_t tickIndex(int32_t id) {
  for (int32_t i = 0; i < count; ++i) {
    if (habits[i].id == id && habits[i].kind == 'm') return i;
  }
  return -1;
}

static void loadTicks(void) {
  const int32_t size = readDone();
  ticked = 0;
  for (int32_t start = 0; start < size;) {
    int32_t end = start;
    while (end < size && buf[end] != '\n') ++end;
    if (end - start > DATE_LEN && sameDate(buf + start, today)) {
      int32_t at = start + DATE_LEN + 1;
      const int32_t i = tickIndex(field(buf, end, &at));
      if (i >= 0) ticked |= 1u << i;
    }
    start = end + 1;
  }
}

// Rewrites done.tsv: the lines of the last KEEP_DAYS - 1 earlier dates (the file is in date order),
// then today's ticks.
static void saveTicks(void) {
  const int32_t size = readDone();
  int32_t dates = 0;
  char last[DATE_LEN] = {0};
  for (int32_t start = 0; start < size;) {
    int32_t end = start;
    while (end < size && buf[end] != '\n') ++end;
    if (end - start > DATE_LEN && !sameDate(buf + start, today) && !sameDate(buf + start, last)) {
      ++dates;
      for (int32_t i = 0; i < DATE_LEN; ++i) last[i] = buf[start + i];
    }
    start = end + 1;
  }
  int32_t skip = dates - (KEEP_DAYS - 1);
  int32_t w = 0;
  last[0] = 0;
  for (int32_t start = 0; start < size;) {
    int32_t end = start;
    while (end < size && buf[end] != '\n') ++end;
    if (end - start > DATE_LEN && !sameDate(buf + start, today)) {
      if (!sameDate(buf + start, last)) {
        --skip;
        for (int32_t i = 0; i < DATE_LEN; ++i) last[i] = buf[start + i];
      }
      if (skip < 0) {
        for (int32_t i = start; i < end; ++i) buf[w++] = buf[i];  // w <= start: safe in place
        buf[w++] = '\n';
      }
    }
    start = end + 1;
  }
  for (int32_t i = 0; i < count && w + DATE_LEN + 13 <= (int32_t)sizeof(buf); ++i) {
    if (!(ticked >> i & 1u)) continue;
    for (int32_t k = 0; k < DATE_LEN; ++k) buf[w++] = today[k];
    buf[w++] = '\t';
    w += num(habits[i].id, buf + w);
    buf[w++] = '\n';
  }
  if (w > 0) {
    ttl_out_write(TTL_STR("done.tsv"), buf, w, 0);
  } else {
    ttl_out_remove(TTL_STR("done.tsv"));
  }
}

static void setToday(void) {
  const int32_t ymd = ttl_time_now(TTL_TIME_YMD);
  hasDate = ymd > 0;
  if (!hasDate) return;
  const int32_t parts[3] = {ymd / 10000, ymd / 100 % 100, ymd % 100};
  char digits[11];
  num(parts[0], today);
  for (int32_t p = 1, at = 4; p < 3; ++p, at += 3) {
    today[at] = '-';
    num(parts[p] + 100, digits);  // "1MM": always two digits after the 1
    today[at + 1] = digits[1];
    today[at + 2] = digits[2];
  }
}

TTL_EXPORT(tta_init) void tta_init(void) {
  setToday();
  loadHabits();
  if (hasDate) loadTicks();
  ttl_rows_clear();
  ttl_rows_add(TTL_ROW_HEADER, 0, 0, TTL_STR("Today"));
  if (!count) ttl_rows_add(TTL_ROW_TEXT, 0, 0, TTL_STR("Add habits on the portal"));
  if (!hasDate) ttl_rows_add(TTL_ROW_TEXT, 0, 0, TTL_STR("Sync once to set the date"));
  firstRow = ttl_rows_get(TTL_ROWS_COUNT);
  for (int32_t i = 0; i < count; ++i) {
    const Habit* h = &habits[i];
    if (h->kind == 'm') {
      ttl_rows_add(TTL_ROW_CHECK, (int32_t)(ticked >> i & 1u), 0, list + h->nameAt, h->nameLen);
    } else {
      ttl_rows_add(TTL_ROW_PROGRESS, progress(h), h->goal, list + h->nameAt, h->nameLen);
    }
  }
  ttl_badge_set(left());
}

TTL_EXPORT(tta_on_button) void tta_on_button(int32_t id, int32_t kind) {
  (void)kind;
  const int32_t i = ttl_rows_get(TTL_ROWS_FOCUS) - firstRow;
  if (id != TTL_BTN_CONFIRM || !hasDate || i < 0 || i >= count || habits[i].kind != 'm') return;
  ticked ^= 1u << i;
  ttl_rows_set(firstRow + i, (int32_t)(ticked >> i & 1u), 0);
  saveTicks();
  ttl_badge_set(left());
}

TTL_EXPORT(tta_on_draw) void tta_on_draw(void) {
  ttl_ui_clear();
  ttl_ui_header(TTL_STR("Habits"));
  ttl_rows_show();
  ttl_ui_hints(TTL_STR("Back\nTick\nUp\nDown"));
}

TTL_EXPORT(tta_on_exit) void tta_on_exit(void) { ttl_badge_set(left()); }
