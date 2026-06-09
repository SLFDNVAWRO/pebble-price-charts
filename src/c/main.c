#include <pebble.h>

// ---------------------------------------------------------------------------
// Price Charts  -  candlestick viewer for stocks / futures / crypto
//
//   UP / DOWN      : switch interval screen (5M / 1H / 1D)
//   SELECT (tap)   : next symbol in your watchlist
//   SELECT (hold)  : refresh current symbol
//   BACK           : exit
//
// Data is fetched on the phone (see src/pkjs/index.js) from Yahoo Finance and
// pushed to the watch as packed OHLC candles. The watch just renders.
// ---------------------------------------------------------------------------

#define MAX_CANDLES 10
#define NUM_INTERVALS 3

// Persist storage keys
#define PK_SYMBOL 1
#define PK_DATA_BASE 10   // PK_DATA_BASE + interval index

static const char *INTERVAL_NAMES[NUM_INTERVALS] = { "5M", "1H", "1D" };

typedef struct {
  int32_t o, h, l, c;
} Candle;

typedef struct {
  Candle candles[MAX_CANDLES];
  uint8_t count;
  bool valid;
  char last_price[16];
  char change_pct[12];
  char hi_label[16];
  char lo_label[16];
} IntervalData;

static Window *s_window;
static Layer *s_canvas;

static IntervalData s_data[NUM_INTERVALS];
static char s_symbol[20] = "";
static char s_status[40] = "Loading...";
static int s_interval = 0;          // which screen is showing
static bool s_loading = true;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static int32_t read_i32_le(const uint8_t *p) {
  return (int32_t)((uint32_t)p[0] |
                   ((uint32_t)p[1] << 8) |
                   ((uint32_t)p[2] << 16) |
                   ((uint32_t)p[3] << 24));
}

static void request_data(int request_type) {
  // request_type: 0 = refresh current symbol, 1 = next symbol
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_int(iter, MESSAGE_KEY_REQUEST, &request_type, sizeof(int), true);
  app_message_outbox_send();
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

static void draw_centered(GContext *ctx, const char *text, GFont font,
                          GRect box, GTextAlignment align) {
  graphics_draw_text(ctx, text, font, box,
                     GTextOverflowModeTrailingEllipsis, align, NULL);
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  const int W = b.size.w;
  const int H = b.size.h;

  GColor fg = GColorBlack;
#if defined(PBL_COLOR)
  fg = GColorBlack;
#endif

  graphics_context_set_text_color(ctx, fg);

  GFont f_sym   = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  GFont f_price = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  GFont f_small = fonts_get_system_font(FONT_KEY_GOTHIC_14);

  IntervalData *d = &s_data[s_interval];

  // ---- Header: symbol + interval (left), last price (right) ----
  draw_centered(ctx, s_symbol[0] ? s_symbol : "—", f_sym,
                GRect(4, 0, W - 8, 22), GTextAlignmentLeft);

  // Interval label, top-right corner small
  draw_centered(ctx, INTERVAL_NAMES[s_interval], f_small,
                GRect(W - 44, 2, 40, 16), GTextAlignmentRight);

  // Last price (big), second line
  const char *price = (d->valid && d->last_price[0]) ? d->last_price : "";
  draw_centered(ctx, price, f_price,
                GRect(4, 20, W - 8, 28), GTextAlignmentLeft);

  // Change % on the right of the price line
  if (d->valid && d->change_pct[0]) {
    GColor change_col = fg;
#if defined(PBL_COLOR)
    change_col = (d->change_pct[0] == '-') ? GColorRed : GColorIslamicGreen;
#endif
    graphics_context_set_text_color(ctx, change_col);
    draw_centered(ctx, d->change_pct, f_sym,
                  GRect(W - 84, 26, 80, 22), GTextAlignmentRight);
    graphics_context_set_text_color(ctx, fg);
  }

  // ---- Chart geometry ----
  const int chart_top = 52;
  const int chart_bottom = H - 22;
  const int chart_left = 4;
  const int chart_right = W - 30;   // leave room for hi/lo price labels
  const int chart_w = chart_right - chart_left;
  const int chart_h = chart_bottom - chart_top;

  // Status / loading / no-data message
  if (!d->valid || d->count == 0) {
    const char *msg = s_loading ? "Loading..." : s_status;
    draw_centered(ctx, msg, f_small,
                  GRect(4, chart_top + chart_h / 2 - 10, W - 8, 20),
                  GTextAlignmentCenter);
    return;
  }

  int n = d->count;

  // Find min low / max high for autosizing
  int32_t lo = d->candles[0].l;
  int32_t hi = d->candles[0].h;
  for (int i = 1; i < n; i++) {
    if (d->candles[i].l < lo) lo = d->candles[i].l;
    if (d->candles[i].h > hi) hi = d->candles[i].h;
  }
  int32_t range = hi - lo;
  if (range <= 0) range = 1;

  // Map a scaled price value to a y pixel (higher price -> smaller y)
  #define MAP_Y(v) (chart_top + (int)(((int64_t)(hi - (v)) * chart_h) / range))

  // Hi / Lo axis labels (right edge)
  graphics_context_set_text_color(ctx, fg);
  draw_centered(ctx, d->hi_label, f_small,
                GRect(chart_right + 1, chart_top - 8, W - chart_right - 2, 16),
                GTextAlignmentRight);
  draw_centered(ctx, d->lo_label, f_small,
                GRect(chart_right + 1, chart_bottom - 8, W - chart_right - 2, 16),
                GTextAlignmentRight);

  // Candle layout
  int slot = chart_w / n;
  if (slot < 4) slot = 4;
  int body_w = slot - 2;
  if (body_w < 2) body_w = 2;
  if (body_w > 16) body_w = 16;

  for (int i = 0; i < n; i++) {
    Candle *cd = &d->candles[i];
    int cx = chart_left + i * slot + slot / 2;

    int y_hi = MAP_Y(cd->h);
    int y_lo = MAP_Y(cd->l);
    int y_o  = MAP_Y(cd->o);
    int y_c  = MAP_Y(cd->c);

    bool up = cd->c >= cd->o;

    GColor body_col = fg;
#if defined(PBL_COLOR)
    body_col = up ? GColorIslamicGreen : GColorRed;
#endif

    graphics_context_set_stroke_color(ctx, body_col);
    graphics_context_set_fill_color(ctx, body_col);

    // Wick
    graphics_draw_line(ctx, GPoint(cx, y_hi), GPoint(cx, y_lo));

    // Body
    int body_top = y_o < y_c ? y_o : y_c;
    int body_bot = y_o < y_c ? y_c : y_o;
    if (body_bot - body_top < 1) body_bot = body_top + 1;  // doji
    GRect body = GRect(cx - body_w / 2, body_top, body_w, body_bot - body_top);

#if defined(PBL_COLOR)
    graphics_fill_rect(ctx, body, 0, GCornerNone);
#else
    // Black & white: up = hollow (outline), down = filled
    if (up) {
      graphics_context_set_fill_color(ctx, GColorWhite);
      graphics_fill_rect(ctx, body, 0, GCornerNone);
      graphics_draw_rect(ctx, body);
    } else {
      graphics_fill_rect(ctx, body, 0, GCornerNone);
    }
#endif
  }

  // ---- Page indicator dots ----
  graphics_context_set_fill_color(ctx, fg);
  graphics_context_set_stroke_color(ctx, fg);
  int dot_r = 3;
  int gap = 12;
  int total = (NUM_INTERVALS - 1) * gap;
  int start_x = W / 2 - total / 2;
  int dot_y = H - 8;
  for (int i = 0; i < NUM_INTERVALS; i++) {
    int dx = start_x + i * gap;
    if (i == s_interval) {
      graphics_fill_circle(ctx, GPoint(dx, dot_y), dot_r);
    } else {
      graphics_draw_circle(ctx, GPoint(dx, dot_y), dot_r);
    }
  }
}

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------

static void load_persisted(void) {
  if (persist_exists(PK_SYMBOL)) {
    persist_read_string(PK_SYMBOL, s_symbol, sizeof(s_symbol));
  }
  for (int i = 0; i < NUM_INTERVALS; i++) {
    if (persist_exists(PK_DATA_BASE + i)) {
      int read = persist_read_data(PK_DATA_BASE + i, &s_data[i],
                                   sizeof(IntervalData));
      if (read != (int)sizeof(IntervalData)) {
        s_data[i].valid = false;
      }
    }
  }
}

static void save_persisted(int interval) {
  persist_write_string(PK_SYMBOL, s_symbol);
  persist_write_data(PK_DATA_BASE + interval, &s_data[interval],
                     sizeof(IntervalData));
}

// ---------------------------------------------------------------------------
// AppMessage
// ---------------------------------------------------------------------------

static void inbox_received(DictionaryIterator *iter, void *context) {
  Tuple *t_status = dict_find(iter, MESSAGE_KEY_STATUS);
  if (t_status) {
    strncpy(s_status, t_status->value->cstring, sizeof(s_status) - 1);
    s_status[sizeof(s_status) - 1] = '\0';
  }

  Tuple *t_symbol = dict_find(iter, MESSAGE_KEY_SYMBOL);
  if (t_symbol) {
    strncpy(s_symbol, t_symbol->value->cstring, sizeof(s_symbol) - 1);
    s_symbol[sizeof(s_symbol) - 1] = '\0';
  }

  Tuple *t_idx = dict_find(iter, MESSAGE_KEY_INTERVAL_INDEX);
  Tuple *t_ohlc = dict_find(iter, MESSAGE_KEY_OHLC);

  // Per-interval failure: index given but no candle data.
  if (t_idx && !t_ohlc) {
    int idx = t_idx->value->int32;
    if (idx >= 0 && idx < NUM_INTERVALS) {
      s_data[idx].valid = false;
      s_data[idx].count = 0;
    }
    s_loading = false;
  }

  if (t_idx && t_ohlc) {
    int idx = t_idx->value->int32;
    if (idx >= 0 && idx < NUM_INTERVALS) {
      IntervalData *d = &s_data[idx];
      int bytes = t_ohlc->length;
      int n = bytes / 16;            // 4 int32 per candle
      if (n > MAX_CANDLES) n = MAX_CANDLES;
      const uint8_t *p = t_ohlc->value->data;
      for (int i = 0; i < n; i++) {
        const uint8_t *q = p + i * 16;
        d->candles[i].o = read_i32_le(q);
        d->candles[i].h = read_i32_le(q + 4);
        d->candles[i].l = read_i32_le(q + 8);
        d->candles[i].c = read_i32_le(q + 12);
      }
      d->count = n;
      d->valid = (n > 0);

      Tuple *t_last = dict_find(iter, MESSAGE_KEY_LAST_PRICE);
      Tuple *t_chg  = dict_find(iter, MESSAGE_KEY_CHANGE_PCT);
      Tuple *t_hi   = dict_find(iter, MESSAGE_KEY_HI_LABEL);
      Tuple *t_lo   = dict_find(iter, MESSAGE_KEY_LO_LABEL);
      if (t_last) { strncpy(d->last_price, t_last->value->cstring, sizeof(d->last_price) - 1); d->last_price[sizeof(d->last_price)-1]='\0'; }
      if (t_chg)  { strncpy(d->change_pct, t_chg->value->cstring, sizeof(d->change_pct) - 1); d->change_pct[sizeof(d->change_pct)-1]='\0'; }
      if (t_hi)   { strncpy(d->hi_label, t_hi->value->cstring, sizeof(d->hi_label) - 1); d->hi_label[sizeof(d->hi_label)-1]='\0'; }
      if (t_lo)   { strncpy(d->lo_label, t_lo->value->cstring, sizeof(d->lo_label) - 1); d->lo_label[sizeof(d->lo_label)-1]='\0'; }

      s_loading = false;
      save_persisted(idx);
    }
  }

  layer_mark_dirty(s_canvas);
}

static void inbox_dropped(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_WARNING, "inbox dropped: %d", reason);
}

// ---------------------------------------------------------------------------
// Buttons
// ---------------------------------------------------------------------------

static void up_click(ClickRecognizerRef rec, void *ctx) {
  s_interval = (s_interval + NUM_INTERVALS - 1) % NUM_INTERVALS;
  layer_mark_dirty(s_canvas);
}

static void down_click(ClickRecognizerRef rec, void *ctx) {
  s_interval = (s_interval + 1) % NUM_INTERVALS;
  layer_mark_dirty(s_canvas);
}

static void select_click(ClickRecognizerRef rec, void *ctx) {
  // Next symbol
  s_loading = true;
  for (int i = 0; i < NUM_INTERVALS; i++) s_data[i].valid = false;
  strncpy(s_status, "Loading...", sizeof(s_status));
  request_data(1);
  layer_mark_dirty(s_canvas);
}

static void select_long_click(ClickRecognizerRef rec, void *ctx) {
  // Refresh current symbol
  s_loading = true;
  strncpy(s_status, "Refreshing...", sizeof(s_status));
  request_data(0);
  layer_mark_dirty(s_canvas);
}

static void click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, up_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, 0, select_long_click, NULL);
}

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_canvas = layer_create(bounds);
  layer_set_update_proc(s_canvas, canvas_update_proc);
  layer_add_child(root, s_canvas);
}

static void window_unload(Window *window) {
  layer_destroy(s_canvas);
}

static void init(void) {
  load_persisted();
  // If we have cached data, don't show loading spinner immediately
  for (int i = 0; i < NUM_INTERVALS; i++) {
    if (s_data[i].valid) s_loading = false;
  }

  app_message_register_inbox_received(inbox_received);
  app_message_register_inbox_dropped(inbox_dropped);
  app_message_open(2048, 256);

  s_window = window_create();
#if defined(PBL_COLOR)
  window_set_background_color(s_window, GColorWhite);
#endif
  window_set_click_config_provider(s_window, click_config);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);

  // Ask the phone for fresh data on launch
  request_data(0);
}

static void deinit(void) {
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
