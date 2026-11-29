// Formation-Spicker für die Pebble – zeigt pro Bild die eigene Position.
// Die Choreo-Daten kommen NICHT aus dem Code, sondern als Text aus den
// App-Einstellungen (Handy) und werden auf der Uhr gespeichert.
#include <pebble.h>

#define MAX_FIGS 40
#define NAME_LEN 40
#define MAX_PAIRS 8

#define KEY_MY 1
#define KEY_LAST 2
#define KEY_COUNT 3
#define KEY_FLIP 4
#define KEY_FIG_BASE 100

typedef struct {
  char name[NAME_LEN];
  uint8_t count;              // Anzahl Nummern in diesem Bild
  uint8_t split;              // 1 = zwei Punkte pro Nummer (z. B. Herr/Dame getrennt)
  int8_t p[MAX_PAIRS][2][2];  // [nummer-1][Punkt A/B][x/y] in halben Einheiten
} Figure;

static Figure s_figs[MAX_FIGS];
static int s_fig_count = 0;
static int s_my = 1;     // meine Nummer
static int s_view = 1;   // gerade angezeigte Nummer (≠ s_my = "nachgucken")
static int s_cur = 0;    // aktuelles Bild
static int s_rx_total = -1;
static int s_picker_val = 1;
// 1 = Jury sitzt bei Y = -8 -> Karte wird um 180° gedreht, damit die Jury oben ist.
// Die angezeigten Zahlen bleiben immer wie im Plan.
static int s_flip = 1;
static char s_time[8];  // aktuelle Uhrzeit für die Kopfzeile

static Window *s_menu_win, *s_detail_win, *s_picker_win;
static MenuLayer *s_menu;
static StatusBarLayer *s_status;
static Layer *s_detail_layer, *s_picker_layer;

// ---------- Hilfsfunktionen ----------

static GColor pair_color(int n) {
#ifdef PBL_COLOR
  switch (n) {
    case 1: return GColorRed;
    case 2: return GColorBlueMoon;
    case 3: return GColorIslamicGreen;
    case 4: return GColorOrange;
    case 5: return GColorPurple;
    case 6: return GColorTiffanyBlue;
    case 7: return GColorWindsorTan;
    default: return GColorDarkGray;
  }
#else
  (void)n;
  return GColorBlack;
#endif
}

// Halbe Einheiten -> "+4,5" / "-2" / "0"
static void fmt_half(char *buf, size_t len, int v) {
  if (v == 0) { snprintf(buf, len, "0"); return; }
  char sign = v < 0 ? '-' : '+';
  int a = v < 0 ? -v : v;
  if (a % 2 == 0) snprintf(buf, len, "%c%d", sign, a / 2);
  else snprintf(buf, len, "%c%d,5", sign, a / 2);
}

static bool in_fig(const Figure *f, int n) { return n >= 1 && n <= f->count; }

static void load_all(void) {
  s_my = persist_exists(KEY_MY) ? persist_read_int(KEY_MY) : 1;
  s_flip = persist_exists(KEY_FLIP) ? persist_read_int(KEY_FLIP) : 1;
  if (s_my < 1 || s_my > MAX_PAIRS) s_my = 1;
  s_view = s_my;
  s_fig_count = persist_exists(KEY_COUNT) ? persist_read_int(KEY_COUNT) : 0;
  if (s_fig_count < 0 || s_fig_count > MAX_FIGS) s_fig_count = 0;
  for (int i = 0; i < s_fig_count; i++) {
    if (persist_read_data(KEY_FIG_BASE + i, &s_figs[i], sizeof(Figure)) != (int)sizeof(Figure)) {
      s_fig_count = i;
      break;
    }
  }
  s_cur = persist_exists(KEY_LAST) ? persist_read_int(KEY_LAST) : 0;
  if (s_cur < 0 || s_cur >= s_fig_count) s_cur = 0;
}

static void refresh_all(void) {
  if (s_menu) {
    menu_layer_reload_data(s_menu);
    if (s_fig_count > 0) {
      menu_layer_set_selected_index(s_menu, (MenuIndex){0, s_cur}, MenuRowAlignCenter, false);
    }
  }
  if (s_detail_layer) layer_mark_dirty(s_detail_layer);
}

// ---------- Kommunikation mit dem Handy ----------

static void request_data(void) {
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) == APP_MSG_OK) {
    dict_write_uint8(it, MESSAGE_KEY_Cmd, 1);  // 1 = "bitte Daten schicken"
    app_message_outbox_send();
  }
}

static void inbox_received(DictionaryIterator *it, void *ctx) {
  Tuple *t;
  if ((t = dict_find(it, MESSAGE_KEY_Cmd))) {
    // Handy meldet sich (JS bereit). Ohne Daten -> anfordern.
    if (t->value->int32 == 2 && s_fig_count == 0) request_data();
  }
  if ((t = dict_find(it, MESSAGE_KEY_Total))) {
    s_rx_total = t->value->int32;
    if (s_rx_total > MAX_FIGS) s_rx_total = MAX_FIGS;
    if (s_rx_total == 0) {
      s_fig_count = 0;
      persist_write_int(KEY_COUNT, 0);
      refresh_all();
    }
  }
  Tuple *ti = dict_find(it, MESSAGE_KEY_Index);
  Tuple *tn = dict_find(it, MESSAGE_KEY_Name);
  Tuple *td = dict_find(it, MESSAGE_KEY_Data);
  if (ti && tn && td && s_rx_total > 0) {
    int i = ti->value->int32;
    if (i < 0 || i >= s_rx_total) return;
    Figure *f = &s_figs[i];
    memset(f, 0, sizeof(Figure));
    strncpy(f->name, tn->value->cstring, NAME_LEN - 1);
    const uint8_t *d = td->value->data;
    if (td->length >= 2 + MAX_PAIRS * 4) {
      f->count = d[0] > MAX_PAIRS ? MAX_PAIRS : d[0];
      f->split = d[1];
      for (int k = 0; k < MAX_PAIRS * 4; k++) ((int8_t *)f->p)[k] = (int8_t)d[2 + k];
    }
    persist_write_data(KEY_FIG_BASE + i, f, sizeof(Figure));
    if (i == s_rx_total - 1) {  // letztes Bild angekommen
      s_fig_count = s_rx_total;
      persist_write_int(KEY_COUNT, s_fig_count);
      if (s_cur >= s_fig_count) s_cur = 0;
      s_rx_total = -1;
      refresh_all();
      vibes_short_pulse();
    }
  }
}

// ---------- Nummer + Jury-Seite festlegen ----------
// Zwei Felder: erst Nummer (hoch/runter), Mitte -> Jury-Seite (hoch/runter), Mitte -> speichern.

static int s_picker_field = 0;  // 0 = Nummer, 1 = Jury
static int s_picker_flip = 1;

static void picker_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  int w = b.size.w, h = b.size.h;
  bool big = h >= 200;
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, "Meine Nummer", fonts_get_system_font(big ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD),
                     GRect(0, big ? 4 : 0, w, 30), GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  int r = big ? 42 : 28;
  GPoint c = GPoint(w / 2, (big ? 36 : 26) + r + 6);
  if (s_picker_field == 0) {  // Fokus-Rahmen
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_context_set_stroke_width(ctx, 3);
    graphics_draw_round_rect(ctx, GRect(c.x - r - 6, c.y - r - 6, 2 * r + 12, 2 * r + 12), 8);
  }
  graphics_context_set_fill_color(ctx, pair_color(s_picker_val));
  graphics_fill_circle(ctx, c, r);
  char num[4];
  snprintf(num, sizeof(num), "%d", s_picker_val);
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorWhite, GColorWhite));
  graphics_draw_text(ctx, num, fonts_get_system_font(big ? FONT_KEY_BITHAM_42_BOLD : FONT_KEY_GOTHIC_28_BOLD),
                     GRect(c.x - r, c.y - (big ? 30 : 20), 2 * r, 50), GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  // Jury-Feld
  int jy = c.y + r + (big ? 12 : 8), jh = big ? 40 : 30;
  GRect jr = GRect(8, jy, w - 16, jh);
  if (s_picker_field == 1) {
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, jr, 6, GCornersAll);
    graphics_context_set_text_color(ctx, GColorWhite);
  } else {
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_round_rect(ctx, jr, 6);
    graphics_context_set_text_color(ctx, GColorBlack);
  }
  graphics_draw_text(ctx, s_picker_flip ? "Jury bei Y = -8" : "Jury bei Y = +8",
                     fonts_get_system_font(big ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD),
                     GRect(jr.origin.x, jy + (big ? 4 : 2), jr.size.w, jh), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);

  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, s_picker_field == 0 ? "hoch/runter = Nummer, Mitte = weiter"
                                              : "hoch/runter = Seite, Mitte = OK",
                     fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(0, h - (big ? 22 : 18), w, 18), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
}

static void picker_change(int d) {
  if (s_picker_field == 0) {
    s_picker_val += d;
    if (s_picker_val < 1) s_picker_val = MAX_PAIRS;
    if (s_picker_val > MAX_PAIRS) s_picker_val = 1;
  } else {
    s_picker_flip = !s_picker_flip;
  }
  layer_mark_dirty(s_picker_layer);
}
static void picker_up(ClickRecognizerRef r, void *c) { picker_change(-1); }
static void picker_down(ClickRecognizerRef r, void *c) { picker_change(1); }
static void picker_select(ClickRecognizerRef r, void *c) {
  if (s_picker_field == 0) {
    s_picker_field = 1;
    layer_mark_dirty(s_picker_layer);
    return;
  }
  s_my = s_picker_val;
  s_view = s_my;
  s_flip = s_picker_flip;
  persist_write_int(KEY_MY, s_my);
  persist_write_int(KEY_FLIP, s_flip);
  window_stack_remove(s_picker_win, true);
  refresh_all();
}
static void picker_back(ClickRecognizerRef r, void *c) {
  if (s_picker_field == 1) {
    s_picker_field = 0;
    layer_mark_dirty(s_picker_layer);
  } else {
    window_stack_remove(s_picker_win, true);  // abbrechen ohne speichern
  }
}
static void picker_clicks(void *c) {
  window_single_click_subscribe(BUTTON_ID_UP, picker_up);
  window_single_click_subscribe(BUTTON_ID_DOWN, picker_down);
  window_single_click_subscribe(BUTTON_ID_SELECT, picker_select);
  window_single_click_subscribe(BUTTON_ID_BACK, picker_back);
}
static void picker_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_picker_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_picker_layer, picker_update);
  layer_add_child(root, s_picker_layer);
}
static void picker_unload(Window *w) {
  layer_destroy(s_picker_layer);
  s_picker_layer = NULL;
}
static void show_picker(void) {
  s_picker_val = s_my;
  s_picker_flip = s_flip;
  s_picker_field = 0;
  if (!window_stack_contains_window(s_picker_win)) window_stack_push(s_picker_win, true);
}

// ---------- Detailansicht ----------

static void draw_detail(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  int w = b.size.w, h = b.size.h;
  bool big = h >= 200;
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  if (s_fig_count == 0) return;
  const Figure *f = &s_figs[s_cur];
  bool peek = s_view != s_my;

  // Kopfzeile: Bildnummer + Name (orange beim Nachgucken)
  int head = big ? 24 : 20;
  graphics_context_set_fill_color(ctx, peek ? PBL_IF_COLOR_ELSE(GColorOrange, GColorBlack) : GColorBlack);
  graphics_fill_rect(ctx, GRect(0, 0, w, head), 0, GCornerNone);
  char title[NAME_LEN + 8];
  snprintf(title, sizeof(title), "%d/%d %s", s_cur + 1, s_fig_count, f->name);
  graphics_context_set_text_color(ctx, GColorWhite);
  int time_w = big ? 44 : 36;
  graphics_draw_text(ctx, title, fonts_get_system_font(big ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD),
                     GRect(3, big ? -1 : 1, w - 8 - time_w, head), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  // Uhrzeit rechts in der Kopfzeile (ist ja immer noch eine Uhr)
  graphics_draw_text(ctx, s_time, fonts_get_system_font(big ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD),
                     GRect(w - time_w - 3, big ? -1 : 1, time_w, head), GTextOverflowModeFill,
                     GTextAlignmentRight, NULL);

  // Karte: Reichweite an die Daten anpassen (mind. ±6, max ±8)
  int range = 6;
  for (int n = 0; n < f->count; n++)
    for (int k = 0; k < 2; k++)
      for (int a = 0; a < 2; a++) {
        int v = f->p[n][k][a];
        v = v < 0 ? -v : v;
        int u = (v + 1) / 2;
        if (u > range) range = u;
      }
  if (range > 8) range = 8;

  int jury_h = big ? 14 : 12;
  int map_max = big ? 120 : 86;
  int cell = map_max / (2 * range);
  int m = cell * 2 * range;
  int mx = 4, my = head + jury_h + 2;

  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, "JURY", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(mx, head - 2, m, jury_h + 4), GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  graphics_context_set_stroke_width(ctx, 1);
  graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorLightGray, GColorBlack));
  for (int i = 0; i <= 2 * range; i++) {
    if (i == range) continue;
#ifdef PBL_COLOR
    graphics_draw_line(ctx, GPoint(mx + i * cell, my), GPoint(mx + i * cell, my + m));
    graphics_draw_line(ctx, GPoint(mx, my + i * cell), GPoint(mx + m, my + i * cell));
#endif
  }
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_rect(ctx, GRect(mx, my, m + 1, m + 1));
  int cx = mx + m / 2, cy = my + m / 2;
  graphics_draw_line(ctx, GPoint(cx, my), GPoint(cx, my + m));
  graphics_draw_line(ctx, GPoint(mx, cy), GPoint(mx + m, cy));

  // erst alle anderen, dann die angezeigte Nummer groß obendrauf
  int r_small = big ? 3 : 2, r_big = big ? 6 : 5;
  for (int pass = 0; pass < 2; pass++) {
    for (int n = 1; n <= f->count; n++) {
      bool sel = (n == s_view);
      if ((pass == 0) == sel) continue;
      for (int k = 0; k < (f->split ? 2 : 1); k++) {
        int sg = s_flip ? -1 : 1;  // gedreht: x und y spiegeln
        GPoint pt = GPoint(cx + sg * f->p[n - 1][k][0] * cell / 2, cy - sg * f->p[n - 1][k][1] * cell / 2);
        if (sel) {
          graphics_context_set_fill_color(ctx, GColorBlack);
          graphics_fill_circle(ctx, pt, r_big + 2);
          graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(pair_color(n), GColorWhite));
          graphics_fill_circle(ctx, pt, r_big);
          if (f->split) {
            graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack));
            graphics_draw_text(ctx, k == 0 ? "A" : "B", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                               GRect(pt.x - 6, pt.y - 10, 12, 14), GTextOverflowModeFill,
                               GTextAlignmentCenter, NULL);
          }
        } else {
          graphics_context_set_fill_color(ctx, pair_color(n));
          graphics_fill_circle(ctx, pt, r_small);
        }
      }
    }
  }

  // rechte Spalte: Nummer im Farbkreis + wer
  int colx = mx + m + 4, colw = w - colx - 2;
  int r = big ? 26 : 18;
  GPoint cc = GPoint(colx + colw / 2, my + r + 2);
  graphics_context_set_fill_color(ctx, pair_color(s_view));
  graphics_fill_circle(ctx, cc, r);
  char num[4];
  snprintf(num, sizeof(num), "%d", s_view);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, num, fonts_get_system_font(big ? FONT_KEY_BITHAM_42_BOLD : FONT_KEY_GOTHIC_28_BOLD),
                     GRect(cc.x - r, cc.y - (big ? 28 : 19), 2 * r, 50), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
  char who[24];
  if (peek) snprintf(who, sizeof(who), "Paar %d\n(du: %d)", s_view, s_my);
  else snprintf(who, sizeof(who), "DU");
  graphics_context_set_text_color(ctx, peek ? PBL_IF_COLOR_ELSE(GColorOrange, GColorBlack) : GColorBlack);
  graphics_draw_text(ctx, who, fonts_get_system_font(big ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD),
                     GRect(colx, cc.y + r + 2, colw, 44), GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

  // unten: Koordinaten groß
  int by = my + m + (big ? 6 : 3);
  int bh = h - by;
  graphics_context_set_text_color(ctx, GColorBlack);
  if (!in_fig(f, s_view)) {
    graphics_draw_text(ctx, "nicht dabei", fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                       GRect(0, by + bh / 2 - 20, w, 34), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    return;
  }
  char xs[8], ys[8];
  if (!f->split) {
    fmt_half(xs, sizeof(xs), f->p[s_view - 1][0][0]);
    fmt_half(ys, sizeof(ys), f->p[s_view - 1][0][1]);
    GFont lab = fonts_get_system_font(FONT_KEY_GOTHIC_14);
    GFont val = fonts_get_system_font(big ? FONT_KEY_BITHAM_42_BOLD : FONT_KEY_GOTHIC_28_BOLD);
    int vy = by + (big ? 6 : 8);
    graphics_draw_text(ctx, "X  seitlich", lab, GRect(0, by - 4, w / 2, 16), GTextOverflowModeFill,
                       GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, s_flip ? "Y  Jury -" : "Y  Jury +", lab, GRect(w / 2, by - 4, w / 2, 16), GTextOverflowModeFill,
                       GTextAlignmentCenter, NULL);
    // Werte mit ",5" sind breiter -> etwas kleinere Schrift, damit nichts abgeschnitten wird
    GFont val_s = fonts_get_system_font(big ? FONT_KEY_BITHAM_30_BLACK : FONT_KEY_GOTHIC_24_BOLD);
    bool xl = strlen(xs) > 3, yl = strlen(ys) > 3;
    graphics_draw_text(ctx, xs, xl ? val_s : val, GRect(0, vy + (xl ? 8 : 0), w / 2, 50),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, ys, yl ? val_s : val, GRect(w / 2, vy + (yl ? 8 : 0), w / 2, 50),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    graphics_context_set_stroke_color(ctx, GColorBlack);
    graphics_draw_line(ctx, GPoint(w / 2, by + 2), GPoint(w / 2, h - 6));
  } else {
    GFont val = fonts_get_system_font(big ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_18_BOLD);
    int rowh = bh / 2;
    for (int k = 0; k < 2; k++) {
      fmt_half(xs, sizeof(xs), f->p[s_view - 1][k][0]);
      fmt_half(ys, sizeof(ys), f->p[s_view - 1][k][1]);
      char line[28];
      snprintf(line, sizeof(line), "%s:  %s | %s", k == 0 ? "A" : "B", xs, ys);
      graphics_draw_text(ctx, line, val, GRect(0, by + k * rowh - (big ? 6 : 3), w, rowh + 6),
                         GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    }
  }
}

static void set_cur(int i) {
  if (i < 0 || i >= s_fig_count) return;
  s_cur = i;
  persist_write_int(KEY_LAST, s_cur);
  layer_mark_dirty(s_detail_layer);
}
static void detail_up(ClickRecognizerRef r, void *c) { set_cur(s_cur - 1); }
static void detail_down(ClickRecognizerRef r, void *c) { set_cur(s_cur + 1); }
static void detail_select(ClickRecognizerRef r, void *c) {
  // andere Nummern durchschalten (meine Zuordnung bleibt)
  int max = s_fig_count ? s_figs[s_cur].count : MAX_PAIRS;
  if (max < 1) max = MAX_PAIRS;
  if (s_my > max) max = s_my;
  s_view = s_view >= max ? 1 : s_view + 1;
  layer_mark_dirty(s_detail_layer);
}
static void detail_select_long(ClickRecognizerRef r, void *c) { show_picker(); }
static void detail_back(ClickRecognizerRef r, void *c) {
  if (s_view != s_my) {  // erst zurück zur eigenen Nummer
    s_view = s_my;
    layer_mark_dirty(s_detail_layer);
  } else {
    window_stack_pop(true);
  }
}
static void detail_clicks(void *c) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 150, detail_up);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 150, detail_down);
  window_single_click_subscribe(BUTTON_ID_SELECT, detail_select);
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, detail_select_long, NULL);
  window_single_click_subscribe(BUTTON_ID_BACK, detail_back);
}
static void detail_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_detail_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_detail_layer, draw_detail);
  layer_add_child(root, s_detail_layer);
}
static void detail_unload(Window *w) {
  layer_destroy(s_detail_layer);
  s_detail_layer = NULL;
  s_view = s_my;
}

// ---------- Liste ----------

static uint16_t menu_rows(MenuLayer *ml, uint16_t sec, void *c) {
  return s_fig_count > 0 ? s_fig_count : 1;
}
static int16_t menu_header_h(MenuLayer *ml, uint16_t sec, void *c) { return MENU_CELL_BASIC_HEADER_HEIGHT; }
static void menu_header(GContext *ctx, const Layer *cell, uint16_t sec, void *c) {
  char buf[40];
  snprintf(buf, sizeof(buf), "Ich: Nr. %d  (lang = ändern)", s_my);
  menu_cell_basic_header_draw(ctx, cell, buf);
}
static void menu_draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *c) {
  if (s_fig_count == 0) {
    menu_cell_basic_draw(ctx, cell, "Keine Daten", "Pebble-App: Einstellungen", NULL);
    return;
  }
  const Figure *f = &s_figs[idx->row];
  char sub[40];
  if (!in_fig(f, s_my)) {
    snprintf(sub, sizeof(sub), "nicht dabei");
  } else {
    char x1[8], y1[8];
    fmt_half(x1, sizeof(x1), f->p[s_my - 1][0][0]);
    fmt_half(y1, sizeof(y1), f->p[s_my - 1][0][1]);
    if (f->split) {
      char x2[8], y2[8];
      fmt_half(x2, sizeof(x2), f->p[s_my - 1][1][0]);
      fmt_half(y2, sizeof(y2), f->p[s_my - 1][1][1]);
      snprintf(sub, sizeof(sub), "A %s|%s  B %s|%s", x1, y1, x2, y2);
    } else {
      snprintf(sub, sizeof(sub), "X %s   Y %s", x1, y1);
    }
  }
  char title[NAME_LEN + 6];
  snprintf(title, sizeof(title), "%d %s", idx->row + 1, f->name);
  menu_cell_basic_draw(ctx, cell, title, sub, NULL);
}
static void menu_select(MenuLayer *ml, MenuIndex *idx, void *c) {
  if (s_fig_count == 0) return;
  s_cur = idx->row;
  persist_write_int(KEY_LAST, s_cur);
  s_view = s_my;
  window_stack_push(s_detail_win, true);
}
static void menu_select_long(MenuLayer *ml, MenuIndex *idx, void *c) { show_picker(); }

static void menu_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  s_status = status_bar_layer_create();  // zeigt die Uhrzeit oben in der Liste
  status_bar_layer_set_colors(s_status, GColorBlack, GColorWhite);
  layer_add_child(root, status_bar_layer_get_layer(s_status));
  b.origin.y += STATUS_BAR_LAYER_HEIGHT;
  b.size.h -= STATUS_BAR_LAYER_HEIGHT;
  s_menu = menu_layer_create(b);
  menu_layer_set_callbacks(s_menu, NULL, (MenuLayerCallbacks){
    .get_num_rows = menu_rows,
    .get_header_height = menu_header_h,
    .draw_header = menu_header,
    .draw_row = menu_draw_row,
    .select_click = menu_select,
    .select_long_click = menu_select_long,
  });
#ifdef PBL_COLOR
  menu_layer_set_highlight_colors(s_menu, GColorBlack, GColorWhite);
#endif
  menu_layer_set_click_config_onto_window(s_menu, w);
  layer_add_child(root, menu_layer_get_layer(s_menu));
}
static void menu_appear(Window *w) { refresh_all(); }
static void menu_unload(Window *w) {
  menu_layer_destroy(s_menu);
  s_menu = NULL;
  status_bar_layer_destroy(s_status);
  s_status = NULL;
}

// ---------- Start ----------

static void update_time(struct tm *t) {
  strftime(s_time, sizeof(s_time), clock_is_24h_style() ? "%H:%M" : "%I:%M", t);
  if (s_detail_layer) layer_mark_dirty(s_detail_layer);
}
static void tick(struct tm *t, TimeUnits changed) { update_time(t); }

static void init(void) {
  load_all();
  time_t now = time(NULL);
  update_time(localtime(&now));
  tick_timer_service_subscribe(MINUTE_UNIT, tick);
  app_message_register_inbox_received(inbox_received);
  app_message_open(256, 64);

  s_picker_win = window_create();
  window_set_click_config_provider(s_picker_win, picker_clicks);
  window_set_window_handlers(s_picker_win, (WindowHandlers){.load = picker_load, .unload = picker_unload});

  s_detail_win = window_create();
  window_set_click_config_provider(s_detail_win, detail_clicks);
  window_set_window_handlers(s_detail_win, (WindowHandlers){.load = detail_load, .unload = detail_unload});

  s_menu_win = window_create();
  window_set_window_handlers(s_menu_win, (WindowHandlers){
    .load = menu_load, .appear = menu_appear, .unload = menu_unload});
  window_stack_push(s_menu_win, false);

  if (!persist_exists(KEY_MY)) show_picker();  // beim ersten Start Nummer festlegen
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  window_destroy(s_picker_win);
  window_destroy(s_detail_win);
  window_destroy(s_menu_win);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
