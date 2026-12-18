#include "homelab_ui.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include <lvgl.h>

#include "display_geometry.h"
#include "hal/board_caps.h"
#include "layout.h"
#include "ota_ui.h"
#include "theme.h"
#include "face.h"
#include "idle.h"
#include "clawd_director.h"

static HomelabData data = {};
static bool        have_data = false;
static uint32_t    data_ms = 0;      // when the last write arrived
static uint32_t    shown_ms = 0;     // when the page came up
static bool        shown_stale = false;
static lv_obj_t*   panel = nullptr;
static bool        auto_shown = false;  // up because of the cycle, not a swipe
static uint32_t    phase_ms = 0;        // when the cycle's current half began

static void on_click(lv_event_t* e) {
    (void)e;
    homelab_ui_hide();
}

static void build(void);

static void show(bool by_cycle) {
    if (ota_ui_visible()) return;   // the update screen comes first
    build();
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(panel);
    shown_ms = millis();
    auto_shown = by_cycle;
}

static lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    return l;
}

// A rounded card like the meters' (THEME_PANEL), its contents laid out by
// the caller in absolute coordinates inside it.
static lv_obj_t* card(lv_obj_t* parent, int16_t x, int16_t y, int16_t w, int16_t h) {
    lv_obj_t* c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_pos(c, x, y);
    lv_obj_set_size(c, w, h);
    lv_obj_set_style_bg_color(c, THEME_PANEL, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, 16, 0);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE);
    return c;
}

static lv_color_t state_color(uint8_t st) {
    switch (st) {
    case HL_UP:    return THEME_GREEN;
    case HL_DOWN:  return THEME_RED;
    case HL_MAINT: return THEME_DIM;
    default:       return THEME_AMBER;
    }
}

static void build(void) {
    const BoardCaps& caps = board_caps();
    const DisplayGeometry g = display_geometry();
    const Layout L = layout_compute({ g.width, g.height, caps.round_panel });

    if (!panel) {
        panel = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(panel);
        lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(panel, on_click, LV_EVENT_CLICKED, nullptr);
        lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    } else {
        lv_obj_clean(panel);
    }
    lv_obj_set_size(panel, g.width, g.height);
    lv_obj_set_style_bg_color(panel, THEME_BG, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);

    const lv_font_t* title_f = L.reset_font;   // smaller than "Usage": room for three cards
    // Smaller than the meters' text: the page holds three cards.
    const lv_font_t* row_f   = L.pill_font;
    const lv_font_t* small_f = L.pill_font;
    const int16_t row_h   = (int16_t)(lv_font_get_line_height(row_f) * 12 / 10);
    const int16_t small_h = (int16_t)lv_font_get_line_height(small_f);
    const int16_t pad     = L.pad_x > 0 ? L.pad_x : 12;
    const int16_t gap     = (int16_t)(g.height / 40 + 4);

    // Content column: the meters' cards on a square panel, the pairing
    // hint's width (already inside the circle) on a round one.
    const int16_t cw = caps.round_panel ? L.pair_w : (L.card[0].w > 0 ? L.card[0].w : (int16_t)(g.width - 2 * pad));
    const int16_t x0 = (int16_t)((g.width - cw) / 2);
    const int16_t bottom = (int16_t)(g.height - (caps.round_panel ? g.height / 8 : gap));

    shown_stale = have_data && (millis() - data_ms) > HOMELAB_UI_STALE_MS;
    lv_obj_t* t = label(panel, title_f, shown_stale ? THEME_DIM : THEME_TEXT,
                        shown_stale ? "Homelab (stale)" : "Homelab");
    lv_obj_update_layout(t);
    int16_t y = caps.round_panel ? (int16_t)(g.height / 10) : (int16_t)(L.title_y[0] / 2);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, y);
    y = (int16_t)(y + lv_obj_get_height(t) + gap);

    if (!have_data) {
        lv_obj_t* n = label(panel, small_f, THEME_DIM, "Waiting for data from the app");
        lv_obj_align(n, LV_ALIGN_CENTER, 0, 0);
        return;
    }

    // ---- services: two columns of a status dot and a name ----
    if (data.n_svc) {
        const int rows = (data.n_svc + 1) / 2;
        const int16_t h = (int16_t)(rows * row_h + 2 * pad / 2);
        if (y + h <= bottom) {
            lv_obj_t* c = card(panel, x0, y, cw, h);
            const int16_t col_w = (int16_t)((cw - 2 * pad) / 2);
            const int16_t dot = (int16_t)(lv_font_get_line_height(row_f) / 2);
            for (int i = 0; i < data.n_svc; i++) {
                const int16_t cx = (int16_t)(pad + (i % 2) * col_w);
                const int16_t cy = (int16_t)(pad / 2 + (i / 2) * row_h);
                lv_obj_t* d = lv_obj_create(c);
                lv_obj_remove_style_all(d);
                lv_obj_set_size(d, dot, dot);
                lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_bg_color(d, state_color(data.svc[i].state), 0);
                lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
                lv_obj_set_pos(d, cx, (int16_t)(cy + (row_h - dot) / 2));
                lv_obj_t* n = label(c, row_f, data.svc[i].state == HL_DOWN ? THEME_RED : THEME_TEXT,
                                    data.svc[i].name);
                lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
                lv_obj_set_size(n, (int16_t)(col_w - dot - 10), (int16_t)lv_font_get_line_height(row_f));
                lv_obj_set_pos(n, (int16_t)(cx + dot + 8), (int16_t)(cy + (row_h - lv_font_get_line_height(row_f)) / 2));
            }
            y = (int16_t)(y + h + gap);
        }
    }

    // ---- stats: two columns of "label value" ----
    if (data.n_stat) {
        const int rows = (data.n_stat + 1) / 2;
        const int16_t h = (int16_t)(rows * row_h + pad);
        if (y + h <= bottom) {
            lv_obj_t* c = card(panel, x0, y, cw, h);
            const int16_t col_w = (int16_t)((cw - 2 * pad) / 2);
            for (int i = 0; i < data.n_stat; i++) {
                const int16_t cx = (int16_t)(pad + (i % 2) * col_w);
                const int16_t cy = (int16_t)(pad / 2 + (i / 2) * row_h + (row_h - lv_font_get_line_height(row_f)) / 2);
                lv_obj_t* l = label(c, row_f, THEME_DIM, data.stat[i].label);
                lv_obj_set_pos(l, cx, cy);
                lv_obj_update_layout(l);
                lv_obj_t* v = label(c, row_f, THEME_TEXT, data.stat[i].value);
                lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
                const int16_t lw = (int16_t)(lv_obj_get_width(l) + 10);
                lv_obj_set_size(v, (int16_t)(col_w - lw - 6), (int16_t)lv_font_get_line_height(row_f));
                lv_obj_set_pos(v, (int16_t)(cx + lw), cy);
            }
            y = (int16_t)(y + h + gap);
        }
    }

    // ---- now playing: one card, a line and a progress bar per stream ----
    if (data.n_np) {
        const int16_t bar_h = (int16_t)(g.height >= 300 ? 6 : 4);
        const int16_t item_h = (int16_t)(row_h + bar_h + 8);
        int n = data.n_np;
        while (n > 0 && y + n * item_h + pad > bottom) n--;
        if (n > 0) {
            lv_obj_t* c = card(panel, x0, y, cw, (int16_t)(n * item_h + pad));
            for (int i = 0; i < n; i++) {
                const HomelabPlaying& p = data.np[i];
                const int16_t iy = (int16_t)(pad / 2 + i * item_h);
                char line[sizeof(p.who) + sizeof(p.title) + 4];
                if (p.who[0]) snprintf(line, sizeof(line), "%s: %s", p.who, p.title);
                else          snprintf(line, sizeof(line), "%s", p.title);
                lv_obj_t* tl = label(c, row_f, THEME_TEXT, line);
                lv_label_set_long_mode(tl, LV_LABEL_LONG_SCROLL_CIRCULAR);
                lv_obj_set_size(tl, (int16_t)(cw - 2 * pad), (int16_t)lv_font_get_line_height(row_f));
                lv_obj_set_pos(tl, pad, iy);
                if (p.pct < 0) continue;
                lv_obj_t* b = lv_bar_create(c);
                lv_obj_remove_style_all(b);
                lv_obj_set_size(b, (int16_t)(cw - 2 * pad), bar_h);
                lv_obj_set_pos(b, pad, (int16_t)(iy + row_h));
                lv_obj_set_style_bg_color(b, THEME_BAR_BG, LV_PART_MAIN);
                lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
                lv_obj_set_style_radius(b, bar_h / 2, LV_PART_MAIN);
                lv_obj_set_style_bg_color(b, THEME_ACCENT, LV_PART_INDICATOR);
                lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
                lv_obj_set_style_radius(b, bar_h / 2, LV_PART_INDICATOR);
                lv_bar_set_range(b, 0, 100);
                lv_bar_set_value(b, p.pct, LV_ANIM_OFF);
            }
        }
    } else if (y + small_h <= bottom) {
        lv_obj_t* n = label(panel, small_f, THEME_DIM, "Nothing playing");
        lv_obj_align(n, LV_ALIGN_TOP_MID, 0, y);
    }
}

void homelab_ui_set(const HomelabData* d) {
    if (!d) return;
    data = *d;
    have_data = true;
    data_ms = millis();
    if (homelab_ui_visible()) build();
}

void homelab_ui_show(void) { show(false); }

void homelab_ui_hide(void) {
    if (panel) lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
    auto_shown = false;
    phase_ms = millis();   // the meters get a whole turn before the cycle comes back
}

void homelab_ui_toggle(void) {
    if (homelab_ui_visible()) homelab_ui_hide();
    else homelab_ui_show();
}

bool homelab_ui_visible(void) {
    return panel && !lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN);
}

void homelab_ui_tick(void) {
    const uint32_t now = millis();
    const uint32_t cycle_ms = have_data ? (uint32_t)data.cycle_s * 1000u : 0;
    const bool fresh = have_data && now - data_ms <= HOMELAB_UI_STALE_MS;
    // Anything more important on screen holds the cycle: an alert, the
    // screensaver face, an update, or the panel dark.
    const bool held = ota_ui_visible() || face_visible() || director_alert_active() || idle_is_asleep();

    if (!homelab_ui_visible()) {
        if (held || !cycle_ms || !fresh) {
            phase_ms = now;   // the meters' turn starts over once it's clear
            return;
        }
        if (now - phase_ms >= cycle_ms) {
            show(true);
            phase_ms = now;
        }
        return;
    }
    if (ota_ui_visible()) {
        homelab_ui_hide();
        return;
    }
    if (auto_shown) {
        if (held || !cycle_ms || now - phase_ms >= cycle_ms) {
            homelab_ui_hide();
            return;
        }
    } else if (now - shown_ms > HOMELAB_UI_SHOW_MS) {
        homelab_ui_hide();
        return;
    }
    // Data went stale while it was up: say so.
    if (have_data && !shown_stale && millis() - data_ms > HOMELAB_UI_STALE_MS) build();
    lv_obj_t* top = lv_obj_get_parent(panel);
    if (lv_obj_get_index(panel) != (int32_t)lv_obj_get_child_count(top) - 1) lv_obj_move_foreground(panel);
}

void homelab_ui_relayout(void) {
    if (!panel) return;
    const bool visible = homelab_ui_visible();
    const bool by_cycle = auto_shown;
    lv_obj_delete(panel);
    panel = nullptr;
    if (visible) show(by_cycle);
}
