// Formation-Spicker für die Pebble – zeigt pro Bild die eigene Position.
// Die Choreo-Daten kommen NICHT aus dem Code, sondern als Text/Code aus den
// App-Einstellungen (Handy) und werden auf der Uhr gespeichert.
#include <pebble.h>

#define MAX_FIGS 48
#define NAME_LEN 24
#define MAX_PAIRS 8
#define DATA_LEN (2 + MAX_PAIRS * 4 + 4)

// Speicher-Schlüssel (3 und 100+ waren das alte Format und werden aufgeräumt)
#define KEY_MY 1
#define KEY_LAST 2
#define KEY_OLD_COUNT 3
#define KEY_FLIP 4
#define KEY_COUNT 5
#define KEY_COLORS 6
#define KEY_MIRROR 7
#define KEY_DIRTY 8
#define KEY_OLD_FIG_BASE 100
#define KEY_FIG_BASE 300

typedef struct {
  char name[NAME_LEN];
  uint8_t count;              // Anzahl Nummern in diesem Bild
  uint8_t split;              // 1 = zwei Punkte pro Nummer (z. B. Herr/Dame getrennt)
  int8_t p[MAX_PAIRS][2][2];  // [nummer-1][Punkt A/B][x/y] in halben Einheiten
  int32_t t_ms;               // Zeitpunkt in der Musik in ms, -1 = keine Zeit
} Figure;

static Figure s_figs[MAX_FIGS];
static int s_fig_count = 0;
static int s_my = 1;     // meine Nummer
static int s_view = 1;   // gerade angezeigte Nummer (≠ s_my = "nachgucken")
static int s_cur = 0;    // aktuelles Bild
static int s_rx_total = -1;
// 1 = Jury sitzt bei Y = -8 -> Karte wird um 180° gedreht, damit die Jury oben ist.
// Die angezeigten Zahlen bleiben immer wie im Plan.
static int s_flip = 1;
static int s_mirror = 0;          // links/rechts spiegeln (Einstellung am Handy)
static uint8_t s_colors[MAX_PAIRS];  // eigene Farben aus dem Code, 0 = Standard
static uint64_t s_dirty = 0;      // auf der Uhr geänderte Bilder, die noch ans Handy müssen
static int s_sending = -1;
static char s_time[8];  // aktuelle Uhrzeit für die Kopfzeile

// Live-Modus
static bool s_live = false;
static int64_t s_live_base = 0;   // Systemzeit (ms), die Musik-Sekunde 0 entspricht
static AppTimer *s_live_timer = NULL;

// Bearbeiten
static bool s_edit = false;
static int s_edit_field = 0;      // 0 = X, 1 = Y (bei getrennten Paaren 2/3 = B)
static Figure s_edit_backup;

static Window *s_menu_win, *s_detail_win, *s_picker_win;
static MenuLayer *s_menu;
static StatusBarLayer *s_status;
static Layer *s_detail_layer, *s_picker_layer;

// ---------- Hilfsfunktionen ----------

static GColor pair_color(int n) {
#ifdef PBL_COLOR
  if (n >= 1 && n <= MAX_PAIRS && s_colors[n - 1]) return (GColor){.argb = s_colors[n - 1]};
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

static GColor text_on(GColor bg) {
#ifdef PBL_COLOR
  return gcolor_legible_over(bg);
#else
  (void)bg;
  return GColorWhite;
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

// ms -> "m:ss"
static void fmt_mmss(char *buf, size_t len, int32_t ms) {
  if (ms < 0) ms = 0;
  int s = (ms / 1000) % 6000;  // max 99:59
  snprintf(buf, len, "%d:%02d", s / 60, s % 60);
}

static bool in_fig(const Figure *f, int n) { return n >= 1 && n <= f->count; }

static int64_t now_ms(void) {
  time_t s;
  uint16_t ms;
  time_ms(&s, &ms);
  return (int64_t)s * 1000 + ms;
}

static void save_dirty(void) { persist_write_data(KEY_DIRTY, &s_dirty, sizeof(s_dirty)); }

static void load_all(void) {
  // altes Speicherformat aufräumen (Platz schaffen)
  if (persist_exists(KEY_OLD_COUNT)) {
    persist_delete(KEY_OLD_COUNT);
    for (int i = 0; i < 40; i++) persist_delete(KEY_OLD_FIG_BASE + i);
  }
  s_my = persist_exists(KEY_MY) ? persist_read_int(KEY_MY) : 1;
  s_flip = persist_exists(KEY_FLIP) ? persist_read_int(KEY_FLIP) : 1;
  s_mirror = persist_exists(KEY_MIRROR) ? persist_read_int(KEY_MIRROR) : 0;
  if (persist_exists(KEY_COLORS)) persist_read_data(KEY_COLORS, s_colors, sizeof(s_colors));
  if (persist_exists(KEY_DIRTY)) persist_read_data(KEY_DIRTY, &s_dirty, sizeof(s_dirty));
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

static void encode_fig(const Figure *f, uint8_t *d) {
  d[0] = f->count;
  d[1] = f->split;
  for (int k = 0; k < MAX_PAIRS * 4; k++) d[2 + k] = (uint8_t)((const int8_t *)f->p)[k];
  uint32_t t = (uint32_t)f->t_ms;
  for (int b = 0; b < 4; b++) d[2 + MAX_PAIRS * 4 + b] = (t >> (8 * b)) & 0xFF;
}

static void decode_fig(Figure *f, const uint8_t *d, int len) {
  f->t_ms = -1;
  if (len < 2 + MAX_PAIRS * 4) return;
  f->count = d[0] > MAX_PAIRS ? MAX_PAIRS : d[0];
  f->split = d[1];
  for (int k = 0; k < MAX_PAIRS * 4; k++) ((int8_t *)f->p)[k] = (int8_t)d[2 + k];
  if (len >= DATA_LEN) {
    uint32_t t = 0;
    for (int b = 0; b < 4; b++) t |= (uint32_t)d[2 + MAX_PAIRS * 4 + b] << (8 * b);
    f->t_ms = (int32_t)t;
  }
}

static void request_data(void) {
  DictionaryIterator *it;
  if (s_sending >= 0) return;
  if (app_message_outbox_begin(&it) == APP_MSG_OK) {
    dict_write_uint8(it, MESSAGE_KEY_Cmd, 1);  // 1 = "bitte Daten schicken"
    app_message_outbox_send();
  }
}

// geänderte Bilder einzeln ans Handy schicken, damit sie dort im Text landen
static void send_next_dirty(void) {
  if (s_sending >= 0 || !s_dirty) return;
  int i = 0;
  while (i < s_fig_count && !(s_dirty & ((uint64_t)1 << i))) i++;
  if (i >= s_fig_count) { s_dirty = 0; save_dirty(); return; }
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
  uint8_t d[DATA_LEN];
  encode_fig(&s_figs[i], d);
  dict_write_uint8(it, MESSAGE_KEY_Cmd, 3);  // 3 = "Bild wurde auf der Uhr geändert"
  dict_write_int32(it, MESSAGE_KEY_Index, i);
  dict_write_cstring(it, MESSAGE_KEY_Name, s_figs[i].name);
  dict_write_data(it, MESSAGE_KEY_Data, d, DATA_LEN);
  if (app_message_outbox_send() == APP_MSG_OK) s_sending = i;
}

static void outbox_sent(DictionaryIterator *it, void *ctx) {
  if (s_sending >= 0) {
    s_dirty &= ~((uint64_t)1 << s_sending);
    save_dirty();
    s_sending = -1;
    send_next_dirty();
  }
}

static void outbox_failed(DictionaryIterator *it, AppMessageResult reason, void *ctx) {
  s_sending = -1;  // nächster Versuch, wenn sich das Handy wieder meldet
}

static void stop_live(void);

static void inbox_received(DictionaryIterator *it, void *ctx) {
  Tuple *t;
  if ((t = dict_find(it, MESSAGE_KEY_Cmd))) {
    // Handy meldet sich (JS bereit): ohne Daten -> anfordern, sonst offene Änderungen schicken
    if (t->value->int32 == 2) {
      if (s_fig_count == 0) request_data();
      else send_next_dirty();
    }
  }
  if ((t = dict_find(it, MESSAGE_KEY_Total))) {
    if (s_live) stop_live();
    s_edit = false;
    s_rx_total = t->value->int32;
    if (s_rx_total > MAX_FIGS) s_rx_total = MAX_FIGS;
    s_dirty = 0;  // neue Daten vom Handy ersetzen alte Änderungen
    save_dirty();
    Tuple *tc = dict_find(it, MESSAGE_KEY_Colors);
    if (tc && tc->length >= MAX_PAIRS) {
      memcpy(s_colors, tc->value->data, MAX_PAIRS);
      persist_write_data(KEY_COLORS, s_colors, sizeof(s_colors));
    }
    Tuple *tm = dict_find(it, MESSAGE_KEY_Mirror);
    if (tm) {
      s_mirror = tm->value->int32 ? 1 : 0;
      persist_write_int(KEY_MIRROR, s_mirror);
    }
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
    decode_fig(f, td->value->data, td->length);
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

static int s_picker_val = 1;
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
  GColor pc = pair_color(s_picker_val);
  graphics_context_set_fill_color(ctx, pc);
  graphics_fill_circle(ctx, c, r);
  char num[4];
  snprintf(num, sizeof(num), "%d", s_picker_val);
  graphics_context_set_text_color(ctx, text_on(pc));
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

// ---------- Live-Modus ----------
// Akkusparend: kein Dauer-Tick. Ein Timer weckt die Uhr höchstens einmal pro Sekunde
// (für den Countdown) und genau zum nächsten Bildwechsel. Nach dem letzten Bild endet
// der Live-Modus von selbst.

static int timed_neighbor(int from, int dir) {
  for (int i = from + dir; i >= 0 && i < s_fig_count; i += dir)
    if (s_figs[i].t_ms >= 0) return i;
  return -1;
}

static int32_t live_t(void) { return (int32_t)(now_ms() - s_live_base); }

static void live_tick(void *ctx);

static void live_schedule(void) {
  if (s_live_timer) app_timer_cancel(s_live_timer);
  int32_t t = live_t();
  int32_t delay = 1000 - (t % 1000 + 1000) % 1000;  // nächste volle Sekunde
  int nx = timed_neighbor(s_cur, 1);
  if (nx >= 0) {
    int32_t dn = s_figs[nx].t_ms - t;
    if (dn > 0 && dn < delay) delay = dn;
  }
  if (delay < 30) delay = 30;
  s_live_timer = app_timer_register(delay, live_tick, NULL);
}

static void stop_live(void) {
  if (s_live_timer) app_timer_cancel(s_live_timer);
  s_live_timer = NULL;
  s_live = false;
  persist_write_int(KEY_LAST, s_cur);
  if (s_detail_layer) layer_mark_dirty(s_detail_layer);
}

static void live_tick(void *ctx) {
  s_live_timer = NULL;
  int32_t t = live_t();
  // passendes Bild: das letzte mit Zeit <= jetzt
  int idx = s_cur;
  int nx;
  while ((nx = timed_neighbor(idx, 1)) >= 0 && s_figs[nx].t_ms <= t) idx = nx;
  if (idx != s_cur) {
    s_cur = idx;
    static const uint32_t seg[] = {90};
    vibes_enqueue_custom_pattern((VibePattern){.durations = seg, .num_segments = 1});
  }
  // 15 s nach dem letzten Bild automatisch aus
  if (timed_neighbor(s_cur, 1) < 0 && t > s_figs[s_cur].t_ms + 15000) {
    vibes_double_pulse();
    stop_live();
    return;
  }
  layer_mark_dirty(s_detail_layer);
  live_schedule();
}

static void start_live(void) {
  if (s_figs[s_cur].t_ms < 0) return;
  s_live = true;
  s_live_base = now_ms() - s_figs[s_cur].t_ms;
  layer_mark_dirty(s_detail_layer);
  live_schedule();
}

// im Live-Modus: "wir sind jetzt bei Bild X" -> Zeit neu ausrichten
static void live_jump(int dir) {
  int j = timed_neighbor(s_cur, dir);
  if (j < 0) return;
  s_cur = j;
  s_live_base = now_ms() - s_figs[s_cur].t_ms;
  layer_mark_dirty(s_detail_layer);
  live_schedule();
}

// ---------- Detailansicht ----------

static GPoint map_pt(int cx, int cy, int cell, int x, int y) {
  int sy = s_flip ? -1 : 1;   // gedreht: x und y umkehren
  int sx = sy * (s_mirror ? -1 : 1);
  return GPoint(cx + sx * x * cell / 2, cy - sy * y * cell / 2);
}

// ein Wert unten, im Bearbeiten-Modus mit hervorgehobenem Feld
static void draw_value(GContext *ctx, const char *txt, GRect r, GFont font, GFont font_small, bool focus, int yoff_small) {
  bool longv = strlen(txt) > 3;
  if (focus) {
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, GRect(r.origin.x + 4, r.origin.y + 4, r.size.w - 8, r.size.h - 4), 6, GCornersAll);
    graphics_context_set_text_color(ctx, GColorWhite);
  } else {
    graphics_context_set_text_color(ctx, GColorBlack);
  }
  GFont f = (longv && font_small) ? font_small : font;
  int dy = (longv && font_small) ? yoff_small : 0;
  graphics_draw_text(ctx, txt, f, GRect(r.origin.x, r.origin.y + dy, r.size.w, r.size.h), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
}

static void draw_detail(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  int w = b.size.w, h = b.size.h;
  bool big = h >= 200;
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  if (s_fig_count == 0) return;
  Figure *f = &s_figs[s_cur];
  bool peek = s_view != s_my;
  int32_t lt = s_live ? live_t() : 0;

  // Kopfzeile: schwarz normal, orange beim Nachgucken, grün live, blau beim Bearbeiten
  int head = big ? 24 : 20;
  GColor hc = GColorBlack;
#ifdef PBL_COLOR
  if (s_edit) hc = GColorCobaltBlue;
  else if (s_live) hc = GColorIslamicGreen;
  else if (peek) hc = GColorOrange;
#endif
  graphics_context_set_fill_color(ctx, hc);
  graphics_fill_rect(ctx, GRect(0, 0, w, head), 0, GCornerNone);
  char title[NAME_LEN + 16];
  if (s_edit) {
    snprintf(title, sizeof(title), "Bearbeiten: %s", f->name);
  } else if (s_live) {
    char mm[16];
    fmt_mmss(mm, sizeof(mm), lt);
    snprintf(title, sizeof(title), "> %s %s", mm, f->name);
  } else {
    snprintf(title, sizeof(title), "%d/%d %s", s_cur + 1, s_fig_count, f->name);
  }
  graphics_context_set_text_color(ctx, GColorWhite);
  int time_w = big ? 44 : 36;
  GFont hf = fonts_get_system_font(big ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD);
  graphics_draw_text(ctx, title, hf, GRect(3, big ? -1 : 1, w - 8 - time_w, head),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  // Uhrzeit rechts in der Kopfzeile (ist ja immer noch eine Uhr)
  graphics_draw_text(ctx, s_time, hf, GRect(w - time_w - 3, big ? -1 : 1, time_w, head), GTextOverflowModeFill,
                     GTextAlignmentRight, NULL);

  // nächstes Bild (für Vorschau des Wegs und Countdown)
  int nx = s_live ? timed_neighbor(s_cur, 1) : (s_cur + 1 < s_fig_count ? s_cur + 1 : -1);
  const Figure *fn = nx >= 0 ? &s_figs[nx] : NULL;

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
#ifdef PBL_COLOR
  graphics_context_set_stroke_color(ctx, GColorLightGray);
  for (int i = 0; i <= 2 * range; i++) {
    if (i == range) continue;
    graphics_draw_line(ctx, GPoint(mx + i * cell, my), GPoint(mx + i * cell, my + m));
    graphics_draw_line(ctx, GPoint(mx, my + i * cell), GPoint(mx + m, my + i * cell));
  }
#endif
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_rect(ctx, GRect(mx, my, m + 1, m + 1));
  int cx = mx + m / 2, cy = my + m / 2;
  graphics_draw_line(ctx, GPoint(cx, my), GPoint(cx, my + m));
  graphics_draw_line(ctx, GPoint(mx, cy), GPoint(mx + m, cy));

  int r_small = big ? 3 : 2, r_big = big ? 6 : 5;
  int npts = f->split ? 2 : 1;

  // Weg zum nächsten Bild für die angezeigte Nummer: dünne Linie + Ring
  if (fn && in_fig(f, s_view) && in_fig(fn, s_view) && !s_edit) {
    for (int k = 0; k < npts; k++) {
      int kn = fn->split ? k : 0;
      GPoint a = map_pt(cx, cy, cell, f->p[s_view - 1][k][0], f->p[s_view - 1][k][1]);
      GPoint z = map_pt(cx, cy, cell, fn->p[s_view - 1][kn][0], fn->p[s_view - 1][kn][1]);
      if (a.x == z.x && a.y == z.y) continue;
      graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(pair_color(s_view), GColorBlack));
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_line(ctx, a, z);
      graphics_context_set_stroke_width(ctx, 2);
      graphics_draw_circle(ctx, z, r_big - 1);
    }
    graphics_context_set_stroke_width(ctx, 1);
  }

  // erst alle anderen, dann die angezeigte Nummer groß obendrauf
  for (int pass = 0; pass < 2; pass++) {
    for (int n = 1; n <= f->count; n++) {
      bool sel = (n == s_view);
      if ((pass == 0) == sel) continue;
      for (int k = 0; k < npts; k++) {
        GPoint pt = map_pt(cx, cy, cell, f->p[n - 1][k][0], f->p[n - 1][k][1]);
        if (sel) {
          graphics_context_set_fill_color(ctx, GColorBlack);
          graphics_fill_circle(ctx, pt, r_big + 2);
          GColor pc = PBL_IF_COLOR_ELSE(pair_color(n), GColorWhite);
          graphics_context_set_fill_color(ctx, pc);
          graphics_fill_circle(ctx, pt, r_big);
          if (f->split) {
            graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(text_on(pc), GColorBlack));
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

  // rechte Spalte: Nummer im Farbkreis + wer (+ Countdown live / Hilfe beim Bearbeiten)
  int colx = mx + m + 4, colw = w - colx - 2;
  int r = big ? 26 : 18;
  GPoint cc = GPoint(colx + colw / 2, my + r + 2);
  GColor vc = pair_color(s_view);
  graphics_context_set_fill_color(ctx, vc);
  graphics_fill_circle(ctx, cc, r);
  char num[4];
  snprintf(num, sizeof(num), "%d", s_view);
  graphics_context_set_text_color(ctx, text_on(vc));
  graphics_draw_text(ctx, num, fonts_get_system_font(big ? FONT_KEY_BITHAM_42_BOLD : FONT_KEY_GOTHIC_28_BOLD),
                     GRect(cc.x - r, cc.y - (big ? 28 : 19), 2 * r, 50), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
  int ty = cc.y + r + 2;
  GFont small_b = fonts_get_system_font(big ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD);
  if (s_edit) {
    graphics_context_set_text_color(ctx, GColorBlack);
    graphics_draw_text(ctx, "hoch/runter\n= ±0,5\nMitte: Feld\nlang: OK", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(colx, ty - 2, colw, 70), GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  } else {
    char who[24];
    if (peek) snprintf(who, sizeof(who), "Paar %d\n(du: %d)", s_view, s_my);
    else snprintf(who, sizeof(who), "DU");
    graphics_context_set_text_color(ctx, peek ? PBL_IF_COLOR_ELSE(GColorOrange, GColorBlack) : GColorBlack);
    graphics_draw_text(ctx, who, small_b, GRect(colx, ty, colw, 44), GTextOverflowModeWordWrap,
                       GTextAlignmentCenter, NULL);
    if (s_live && fn) {
      int32_t left = fn->t_ms - lt;
      char cd[20];
      int secs = (int)((left + 999) / 1000);
      if (secs < 0) secs = 0;
      if (secs > 999) secs = 999;
      snprintf(cd, sizeof(cd), "in %ds", secs);
      graphics_context_set_text_color(ctx, GColorBlack);
      graphics_draw_text(ctx, cd, fonts_get_system_font(big ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD),
                         GRect(colx, my + m - (big ? 30 : 22), colw, 30), GTextOverflowModeFill,
                         GTextAlignmentCenter, NULL);
    }
  }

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
    GFont val_s = fonts_get_system_font(big ? FONT_KEY_BITHAM_30_BLACK : FONT_KEY_GOTHIC_24_BOLD);
    int vy = by + (big ? 6 : 8);
    graphics_context_set_text_color(ctx, GColorBlack);
    graphics_draw_text(ctx, "X  seitlich", lab, GRect(0, by - 4, w / 2, 16), GTextOverflowModeFill,
                       GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, s_flip ? "Y  Jury -" : "Y  Jury +", lab, GRect(w / 2, by - 4, w / 2, 16),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    // Werte mit ",5" sind breiter -> etwas kleinere Schrift, damit nichts abgeschnitten wird
    draw_value(ctx, xs, GRect(0, vy, w / 2, h - vy), val, val_s, s_edit && s_edit_field == 0, 8);
    draw_value(ctx, ys, GRect(w / 2, vy, w / 2, h - vy), val, val_s, s_edit && s_edit_field == 1, 8);
    if (!s_edit) {
      graphics_context_set_stroke_color(ctx, GColorBlack);
      graphics_draw_line(ctx, GPoint(w / 2, by + 2), GPoint(w / 2, h - 6));
    }
  } else {
    GFont val = fonts_get_system_font(big ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_18_BOLD);
    int rowh = bh / 2;
    int lw = big ? 28 : 20;
    int cw = (w - lw) / 2;
    for (int k = 0; k < 2; k++) {
      fmt_half(xs, sizeof(xs), f->p[s_view - 1][k][0]);
      fmt_half(ys, sizeof(ys), f->p[s_view - 1][k][1]);
      int ry = by + k * rowh - (big ? 6 : 3);
      graphics_context_set_text_color(ctx, GColorBlack);
      graphics_draw_text(ctx, k == 0 ? "A" : "B", val, GRect(0, ry, lw, rowh + 6), GTextOverflowModeFill,
                         GTextAlignmentCenter, NULL);
      draw_value(ctx, xs, GRect(lw, ry, cw, rowh + 6), val, NULL, s_edit && s_edit_field == 2 * k, 0);
      draw_value(ctx, ys, GRect(lw + cw, ry, cw, rowh + 6), val, NULL, s_edit && s_edit_field == 2 * k + 1, 0);
    }
  }
}

static void set_cur(int i) {
  if (i < 0 || i >= s_fig_count) return;
  s_cur = i;
  persist_write_int(KEY_LAST, s_cur);
  layer_mark_dirty(s_detail_layer);
}

// --- Bearbeiten ---
static void start_edit(void) {
  Figure *f = &s_figs[s_cur];
  if (!in_fig(f, s_view)) return;
  if (s_live) stop_live();
  s_edit_backup = *f;
  s_edit = true;
  s_edit_field = 0;
  layer_mark_dirty(s_detail_layer);
}
static void edit_change(int d) {
  Figure *f = &s_figs[s_cur];
  int k = s_edit_field / 2, a = s_edit_field % 2;
  int v = f->p[s_view - 1][k][a] + d;
  if (v < -16) v = -16;
  if (v > 16) v = 16;
  f->p[s_view - 1][k][a] = v;
  if (!f->split) f->p[s_view - 1][1][a] = v;  // B = A, wenn nicht getrennt
  layer_mark_dirty(s_detail_layer);
}
static void edit_save(void) {
  s_edit = false;
  persist_write_data(KEY_FIG_BASE + s_cur, &s_figs[s_cur], sizeof(Figure));
  s_dirty |= (uint64_t)1 << s_cur;
  save_dirty();
  vibes_short_pulse();
  layer_mark_dirty(s_detail_layer);
  send_next_dirty();
}
static void edit_cancel(void) {
  s_figs[s_cur] = s_edit_backup;
  s_edit = false;
  layer_mark_dirty(s_detail_layer);
}

// --- Aktionsmenü (Mitte lang) ---
enum { ACT_NONE, ACT_LIVE, ACT_STOP, ACT_EDIT, ACT_PICK };
static int s_action = ACT_NONE;
static ActionMenuLevel *s_action_root;
static char s_edit_label[24];

static void action_chosen(ActionMenu *am, const ActionMenuItem *item, void *ctx) {
  s_action = (int)(intptr_t)action_menu_item_get_action_data(item);
}
static void action_closed(ActionMenu *am, const ActionMenuItem *item, void *ctx) {
  action_menu_hierarchy_destroy(s_action_root, NULL, NULL);
  s_action_root = NULL;
  int a = s_action;
  s_action = ACT_NONE;
  switch (a) {
    case ACT_LIVE: start_live(); break;
    case ACT_STOP: stop_live(); break;
    case ACT_EDIT: start_edit(); break;
    case ACT_PICK: show_picker(); break;
    default: break;
  }
}
static void open_action_menu(void) {
  Figure *f = &s_figs[s_cur];
  s_action_root = action_menu_level_create(3);
  if (s_live) {
    action_menu_level_add_action(s_action_root, "Live stoppen", action_chosen, (void *)(intptr_t)ACT_STOP);
  } else if (f->t_ms >= 0) {
    action_menu_level_add_action(s_action_root, "Live ab hier", action_chosen, (void *)(intptr_t)ACT_LIVE);
  }
  if (in_fig(f, s_view)) {
    snprintf(s_edit_label, sizeof(s_edit_label), "Nr. %d verschieben", s_view);
    action_menu_level_add_action(s_action_root, s_edit_label, action_chosen, (void *)(intptr_t)ACT_EDIT);
  }
  action_menu_level_add_action(s_action_root, "Nummer & Jury", action_chosen, (void *)(intptr_t)ACT_PICK);
  ActionMenuConfig cfg = {
    .root_level = s_action_root,
    .colors = {.background = PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite), .foreground = GColorBlack},
    .align = ActionMenuAlignCenter,
    .did_close = action_closed,
  };
  action_menu_open(&cfg);
}

// --- Tasten ---
static void detail_up(ClickRecognizerRef r, void *c) {
  if (s_edit) edit_change(1);
  else if (s_live) live_jump(-1);
  else set_cur(s_cur - 1);
}
static void detail_down(ClickRecognizerRef r, void *c) {
  if (s_edit) edit_change(-1);
  else if (s_live) live_jump(1);
  else set_cur(s_cur + 1);
}
static void detail_select(ClickRecognizerRef r, void *c) {
  if (s_edit) {
    s_edit_field = (s_edit_field + 1) % (s_figs[s_cur].split ? 4 : 2);
    layer_mark_dirty(s_detail_layer);
    return;
  }
  // andere Nummern durchschalten (meine Zuordnung bleibt)
  int max = s_fig_count ? s_figs[s_cur].count : MAX_PAIRS;
  if (max < 1) max = MAX_PAIRS;
  if (s_my > max) max = s_my;
  s_view = s_view >= max ? 1 : s_view + 1;
  layer_mark_dirty(s_detail_layer);
}
static void detail_select_long(ClickRecognizerRef r, void *c) {
  if (s_edit) edit_save();
  else if (s_fig_count) open_action_menu();
}
static void detail_back(ClickRecognizerRef r, void *c) {
  if (s_edit) {
    edit_cancel();
  } else if (s_view != s_my) {  // erst zurück zur eigenen Nummer
    s_view = s_my;
    layer_mark_dirty(s_detail_layer);
  } else if (s_live) {
    stop_live();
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
  if (s_live) stop_live();
  if (s_edit) edit_cancel();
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
  char sub[48];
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
  if (f->t_ms >= 0) {
    char mm[16];
    fmt_mmss(mm, sizeof(mm), f->t_ms);
    size_t l = strlen(sub);
    snprintf(sub + l, sizeof(sub) - l, "  · %s", mm);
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
  app_message_register_outbox_sent(outbox_sent);
  app_message_register_outbox_failed(outbox_failed);
  app_message_open(256, 128);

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
  if (s_live_timer) app_timer_cancel(s_live_timer);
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
