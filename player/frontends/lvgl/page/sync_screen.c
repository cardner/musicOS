/* page/sync_screen.c - see page/sync_screen.h. */
#include "frontends/lvgl/page/sync_screen.h"
#include "frontends/lvgl/ui/ui_scale.h"
#include "frontends/lvgl/ui/ui_theme.h"
#include "frontends/lvgl/ui/ui_widgets.h"

#include <stdlib.h>

#define SIDE     32
#define INNER_W  (UI_SCREEN_W - 2 * SIDE)
#define RING_SZ  232
#define RING_W   6
#define BTN_H    56
/* The light goes around in about nine seconds.  Each step redraws only the
 * bit of the ring that changed. */
#define STEP_MS  100
#define STEP_DEG 4
#define GLOW_DEG 56
#define SPARK_DEG 20

struct SyncScreen {
    const UiFonts *fonts;
    void (*on_close)(void *ctx);
    void *ctx;
    lv_obj_t *parent;
    /* Built on show and deleted on hide, so that colours and language are
     * always current and nothing is kept between syncs. */
    lv_obj_t *overlay;
    lv_obj_t *title;
    lv_obj_t *from;
    lv_obj_t *ring;
    lv_obj_t *glow;
    lv_obj_t *spark;
    lv_obj_t *big;
    lv_obj_t *caption;
    lv_obj_t *icon;
    lv_obj_t *file;
    lv_obj_t *folder;
    lv_obj_t *note;
    lv_obj_t *amount;
    lv_obj_t *button_label;
    lv_timer_t *timer;
    int angle;
    int permille;
};

static lv_obj_t *line(lv_obj_t *parent, const lv_font_t *font, lv_color_t col,
                      int y, int h) {
    lv_obj_t *l = ui_label_new(parent, "", font, col, SIDE, y);
    ui_label_dot(l, INNER_W, h, LV_TEXT_ALIGN_CENTER);
    return l;
}

/* An arc without a knob that starts at the top. */
static lv_obj_t *arc_new(lv_obj_t *parent, int y, lv_color_t col, lv_opa_t opa,
                         int track) {
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_set_pos(a, (UI_SCREEN_W - RING_SZ) / 2, y);
    lv_obj_set_size(a, RING_SZ, RING_SZ);
    lv_obj_set_style_pad_all(a, 0, 0);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_angles(a, 0, 0);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(a, false);
    lv_obj_set_style_arc_width(a, RING_W, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, C_LINE, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(a, track ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, RING_W, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, col, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, opa, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    return a;
}

static void light_at(SyncScreen *s, int angle) {
    s->angle = angle % 360;
    int spark = s->angle + (GLOW_DEG - SPARK_DEG) / 2;
    lv_arc_set_angles(s->glow, s->angle, (s->angle + GLOW_DEG) % 360);
    lv_arc_set_angles(s->spark, spark % 360, (spark + SPARK_DEG) % 360);
}

static void step_cb(lv_timer_t *t) {
    SyncScreen *s = lv_timer_get_user_data(t);
    light_at(s, s->angle + STEP_DEG);
}

static void set_moving(SyncScreen *s, int on) {
    ui_set_hidden(s->glow, !on);
    ui_set_hidden(s->spark, !on);
    if (on && !s->timer) {
        s->timer = lv_timer_create(step_cb, STEP_MS, s);
    } else if (!on && s->timer) {
        lv_timer_delete(s->timer);
        s->timer = NULL;
    }
}

static void close_cb(lv_event_t *e) {
    SyncScreen *s = lv_event_get_user_data(e);
    if (s && s->on_close) s->on_close(s->ctx);
}

SyncScreen *sync_screen_create(lv_obj_t *parent, const UiFonts *fonts,
                               void (*on_close)(void *ctx), void *ctx) {
    if (!parent || !fonts) return NULL;
    SyncScreen *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->parent = parent;
    s->fonts = fonts;
    s->on_close = on_close;
    s->ctx = ctx;
    return s;
}

void sync_screen_show(SyncScreen *s) {
    if (!s || s->overlay) return;
    const UiFonts *f = s->fonts;
    lv_obj_t *ov = ui_obj_new(s->parent, 0, 0, UI_SCREEN_W, UI_CONTENT_H);
    s->overlay = ov;
    lv_obj_set_style_bg_color(ov, C_BG, 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_set_clickable(ov, true);
    ui_mark_interactive(ov);

    int y = 36 + UI_PANEL_EXTRA / 3;
    s->title = line(ov, f->text_lg, C_STRONG, y, 34);
    s->from = line(ov, f->text_sm, C_MUTED, y + 36, 28);

    y += 104;
    s->ring = arc_new(ov, y, C_ACCENT, LV_OPA_COVER, 1);
    s->glow = arc_new(ov, y, C_STRONG, LV_OPA_20, 0);
    s->spark = arc_new(ov, y, C_STRONG, LV_OPA_40, 0);
    s->permille = 0;
    light_at(s, 300);
    s->big = line(ov, f->text_xl, C_STRONG, y + RING_SZ / 2 - 30, 56);
    s->caption = line(ov, f->text_sm, C_MUTED, y + RING_SZ / 2 + 30, 28);
    s->icon = line(ov, f->icon_3xl, C_ACCENT, y + RING_SZ / 2 - 20, 48);

    y += RING_SZ + 40;
    s->file = line(ov, f->text_base, C_TEXT, y, 30);
    s->folder = line(ov, f->text_sm, C_MUTED, y + 32, 28);
    s->note = line(ov, f->text_base, C_MUTED, y, 88);
    s->amount = line(ov, f->text_sm, C_DIM, y + 94, 28);

    lv_obj_t *btn = ui_button(ov, SIDE, UI_CONTENT_H - BTN_H - 32, INNER_W, BTN_H,
                              "", f->text_base, UI_BTN_OUTLINE, close_cb, s);
    lv_obj_set_style_border_width(btn, 0, 0);
    s->button_label = lv_obj_get_child(btn, 0);
    lv_obj_move_foreground(ov);
}

void sync_screen_hide(SyncScreen *s) {
    if (!s || !s->overlay) return;
    set_moving(s, 0);
    /* The press that closes it is still being handled in there. */
    ui_set_hidden(s->overlay, 1);
    lv_obj_delete_async(s->overlay);
    s->overlay = NULL;
}

int sync_screen_is_open(const SyncScreen *s) { return s && s->overlay; }

void sync_screen_set(SyncScreen *s, const SyncScreenText *t) {
    if (!s || !s->overlay || !t) return;
    lv_color_t col = t->warn ? C_WARN : C_ACCENT;
    ui_label_set_if_changed(s->title, t->title);
    lv_obj_set_style_text_color(s->title, t->warn ? C_WARN : C_STRONG, 0);
    ui_label_set_if_changed(s->from, t->from);
    if (t->permille != s->permille) {
        s->permille = t->permille;
        lv_arc_set_angles(s->ring, 0, t->permille * 360 / 1000);
    }
    lv_obj_set_style_arc_color(s->ring, col, LV_PART_INDICATOR);
    /* An empty arc would still draw its round ends. */
    lv_obj_set_style_arc_opa(s->ring, t->permille * 360 >= 1000 ? LV_OPA_COVER
                                                               : LV_OPA_TRANSP,
                             LV_PART_INDICATOR);
    set_moving(s, t->moving);
    ui_label_set_if_changed(s->big, t->big);
    ui_label_set_if_changed(s->caption, t->caption);
    ui_label_set_if_changed(s->icon, t->big[0] ? "" : t->icon);
    lv_obj_set_style_text_color(s->icon, col, 0);
    ui_label_set_if_changed(s->file, t->file);
    ui_label_set_if_changed(s->folder, t->file[0] ? t->folder : "");
    ui_label_set_if_changed(s->note, t->file[0] ? "" : t->note);
    ui_label_set_if_changed(s->amount, t->amount);
    if (s->button_label) ui_label_set_if_changed(s->button_label, t->button);
}

void sync_screen_destroy(SyncScreen *s) {
    if (!s) return;
    if (s->timer) lv_timer_delete(s->timer);
    if (s->overlay) lv_obj_delete(s->overlay);
    free(s);
}
