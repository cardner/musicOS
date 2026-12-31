/* page/lockscreen.c - see page/lockscreen.h. */
#include "frontends/lvgl/page/lockscreen.h"
#include "frontends/lvgl/ui/assets/note_icon.h"
#include "frontends/lvgl/ui/ui_scale.h"
#include "frontends/lvgl/ui/ui_theme.h"
#include "frontends/lvgl/ui/ui_widgets.h"
#include "shared/i18n.h"
#include "shared/log.h"
#include "shared/region_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LOCK_COVER_SZ    360
#define SLIDE_W          360
#define SLIDE_H          64
#define SLIDE_PAD        6
#define SLIDE_THUMB_SZ   52
#define SLIDE_MAX_X      (SLIDE_W - SLIDE_THUMB_SZ - SLIDE_PAD)
#define SLIDE_SPAN       (SLIDE_MAX_X - SLIDE_PAD)
#define LOCK_TRACK_Y     (UI_CONTENT_H - 108)
#define LOCK_SPLIT_Y     (LOCK_TRACK_Y - 36)
#define LOCK_BOT_H       (UI_CONTENT_H - LOCK_SPLIT_Y)
#define UNLOCK_ANIM_MS   240

struct LockScreen {
    const UiFonts *fonts;
    LockScreenHooks hooks;

    lv_obj_t *overlay;
    lv_obj_t *top_pane;
    lv_obj_t *bot_pane;
    lv_obj_t *time_label;
    lv_obj_t *date_label;
    lv_obj_t *cover_frame;
    lv_obj_t *cover_ph;
    lv_obj_t *cover_img;

    lv_obj_t *track;
    lv_obj_t *hint_label;
    lv_obj_t *thumb;

    lv_draw_buf_t *top_snap;
    lv_draw_buf_t *bot_snap;
    lv_obj_t *top_img;
    lv_obj_t *bot_img;
    int unlocking;

    char time_text[24];
    char date_text[64];
    int visible;

    int dragging;
    int drag_start_px;
    int thumb_start_x;
    int thumb_x;
};

static const UiStrId k_wday_ids[7] = {
    STR_WDAY_SUN, STR_WDAY_MON, STR_WDAY_TUE, STR_WDAY_WED,
    STR_WDAY_THU, STR_WDAY_FRI, STR_WDAY_SAT
};

static const UiStrId k_mon_ids[12] = {
    STR_MON_01, STR_MON_02, STR_MON_03, STR_MON_04,
    STR_MON_05, STR_MON_06, STR_MON_07, STR_MON_08,
    STR_MON_09, STR_MON_10, STR_MON_11, STR_MON_12
};

static void set_thumb_pos(LockScreen *ls, int x) {
    if (x < SLIDE_PAD) x = SLIDE_PAD;
    if (x > SLIDE_MAX_X) x = SLIDE_MAX_X;
    ls->thumb_x = x;
    lv_obj_set_x(ls->thumb, x);

    int progress = (x - SLIDE_PAD) * 255 / SLIDE_SPAN;
    int opa = 255 - (progress * 3) / 2;
    if (opa < 0) opa = 0;
    if (opa > 255) opa = 255;
    lv_obj_set_style_text_opa(ls->hint_label, (lv_opa_t)opa, 0);
}

static void thumb_snap_anim_cb(void *var, int32_t v) {
    set_thumb_pos((LockScreen *)var, (int)v);
}

static void reset_slider(LockScreen *ls, int animate) {
    lv_anim_delete(ls, thumb_snap_anim_cb);
    ls->dragging = 0;
    lv_obj_set_style_bg_color(ls->thumb, C_STRONG, 0);
    if (!animate || ls->thumb_x == SLIDE_PAD) {
        set_thumb_pos(ls, SLIDE_PAD);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ls);
    lv_anim_set_values(&a, ls->thumb_x, SLIDE_PAD);
    lv_anim_set_duration(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, thumb_snap_anim_cb);
    lv_anim_start(&a);
}

static void unlock_anim_exec_cb(void *var, int32_t v) {
    LockScreen *ls = (LockScreen *)var;
    int top_y = -(LOCK_SPLIT_Y * (int)v) / 1000;
    int bot_y = LOCK_SPLIT_Y + (LOCK_BOT_H * (int)v) / 1000;
    if (ls->top_img) lv_obj_set_y(ls->top_img, top_y);
    else if (ls->top_pane) lv_obj_set_y(ls->top_pane, top_y);
    if (ls->bot_img) lv_obj_set_y(ls->bot_img, bot_y);
    else if (ls->bot_pane) lv_obj_set_y(ls->bot_pane, bot_y);
}

static void cleanup_unlock_anim(LockScreen *ls) {
    lv_anim_delete(ls, unlock_anim_exec_cb);
    if (ls->top_img) {
        lv_obj_delete(ls->top_img);
        ls->top_img = NULL;
    }
    if (ls->bot_img) {
        lv_obj_delete(ls->bot_img);
        ls->bot_img = NULL;
    }
    if (ls->top_snap) {
        lv_draw_buf_destroy(ls->top_snap);
        ls->top_snap = NULL;
    }
    if (ls->bot_snap) {
        lv_draw_buf_destroy(ls->bot_snap);
        ls->bot_snap = NULL;
    }
    if (ls->top_pane) {
        lv_obj_set_y(ls->top_pane, 0);
        ui_set_hidden(ls->top_pane, 0);
    }
    if (ls->bot_pane) {
        lv_obj_set_y(ls->bot_pane, LOCK_SPLIT_Y);
        ui_set_hidden(ls->bot_pane, 0);
    }
    ls->unlocking = 0;
}

static void unlock_anim_done_cb(lv_anim_t *a) {
    LockScreen *ls = (LockScreen *)lv_anim_get_user_data(a);
    if (!ls) return;
    cleanup_unlock_anim(ls);
    ls->visible = 0;
    ui_set_hidden(ls->overlay, 1);
    lv_obj_t *parent = lv_obj_get_parent(ls->overlay);
    if (parent) lv_obj_invalidate(parent);
    LOG_I("ui", "lockscreen unlock done\n");
    if (ls->hooks.on_unlock) ls->hooks.on_unlock(ls->hooks.ctx);
}

static void start_unlock_anim(LockScreen *ls) {
    if (!ls || ls->unlocking) return;
    lv_anim_delete(ls, thumb_snap_anim_cb);
    ls->dragging = 0;
    set_thumb_pos(ls, SLIDE_MAX_X);

    if (ls->hooks.on_unlock_start) ls->hooks.on_unlock_start(ls->hooks.ctx);

    lv_obj_update_layout(ls->top_pane);
    lv_obj_update_layout(ls->bot_pane);
    ls->top_snap = lv_snapshot_take(ls->top_pane, LV_COLOR_FORMAT_RGB565);
    ls->bot_snap = lv_snapshot_take(ls->bot_pane, LV_COLOR_FORMAT_RGB565);
    if (ls->top_snap && ls->bot_snap) {
        ls->top_img = lv_image_create(ls->overlay);
        lv_image_set_src(ls->top_img, ls->top_snap);
        lv_obj_set_pos(ls->top_img, 0, 0);
        lv_obj_set_clickable(ls->top_img, false);

        ls->bot_img = lv_image_create(ls->overlay);
        lv_image_set_src(ls->bot_img, ls->bot_snap);
        lv_obj_set_pos(ls->bot_img, 0, LOCK_SPLIT_Y);
        lv_obj_set_clickable(ls->bot_img, false);

        ui_set_hidden(ls->top_pane, 1);
        ui_set_hidden(ls->bot_pane, 1);
    } else {
        if (ls->top_snap) {
            lv_draw_buf_destroy(ls->top_snap);
            ls->top_snap = NULL;
        }
        if (ls->bot_snap) {
            lv_draw_buf_destroy(ls->bot_snap);
            ls->bot_snap = NULL;
        }
    }

    ls->unlocking = 1;
    lv_obj_t *parent = lv_obj_get_parent(ls->overlay);
    if (parent) lv_obj_invalidate(parent);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ls);
    lv_anim_set_user_data(&a, ls);
    lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_duration(&a, UNLOCK_ANIM_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, unlock_anim_exec_cb);
    lv_anim_set_completed_cb(&a, unlock_anim_done_cb);
    lv_anim_start(&a);
    LOG_I("ui", "lockscreen unlock anim\n");
}

static void track_input_cb(lv_event_t *e) {
    LockScreen *ls = (LockScreen *)lv_event_get_user_data(e);
    if (!ls || !ls->visible || ls->unlocking) return;
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_event_get_indev(e);

    if (code == LV_EVENT_PRESSED) {
        if (!indev) return;
        lv_point_t pt;
        lv_indev_get_point(indev, &pt);
        lv_area_t a;
        lv_obj_get_coords(ls->track, &a);
        int local_x = ui_un(pt.x - a.x1);
        /* Accept drag starting on or just next to the thumb handle. */
        if (local_x > ls->thumb_x + SLIDE_THUMB_SZ + 40) return;
        lv_anim_delete(ls, thumb_snap_anim_cb);
        ls->dragging = 1;
        ls->drag_start_px = pt.x;
        ls->thumb_start_x = ls->thumb_x;
        lv_obj_set_style_bg_color(ls->thumb, C_ACCENT, 0);
    } else if (code == LV_EVENT_PRESSING) {
        if (!ls->dragging || !indev) return;
        lv_point_t pt;
        lv_indev_get_point(indev, &pt);
        int dx = ui_un(pt.x - ls->drag_start_px);
        set_thumb_pos(ls, ls->thumb_start_x + dx);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (!ls->dragging) return;
        int unlocked = (ls->thumb_x >= SLIDE_PAD + (SLIDE_SPAN * 65) / 100);
        ls->dragging = 0;
        if (unlocked) {
            start_unlock_anim(ls);
        } else {
            reset_slider(ls, 1);
        }
    }
}

static void refresh_clock(LockScreen *ls) {
    char tbuf[24];
    char dbuf[64];
    const char *pinned = getenv("MUSICOS_CLOCK_OVERRIDE");
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);

    if (pinned && strlen(pinned) == 5) {
        snprintf(tbuf, sizeof(tbuf), "%s", pinned);
    } else if (region_config_clock_24h()) {
        snprintf(tbuf, sizeof(tbuf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    } else {
        int h12 = tm.tm_hour % 12;
        if (h12 == 0) h12 = 12;
        snprintf(tbuf, sizeof(tbuf), "%d:%02d %s", h12, tm.tm_min,
                 tm.tm_hour >= 12 ? "PM" : "AM");
    }

    int mon = tm.tm_mon;
    if (mon < 0 || mon > 11) mon = 0;
    int wday = tm.tm_wday;
    if (wday < 0 || wday > 6) wday = 0;
    snprintf(dbuf, sizeof(dbuf), TR(STR_LOCK_DATE_FMT),
             TR(k_mon_ids[mon]), tm.tm_mday, TR(k_wday_ids[wday]));

    if (strcmp(tbuf, ls->time_text) != 0) {
        snprintf(ls->time_text, sizeof(ls->time_text), "%s", tbuf);
        lv_label_set_text(ls->time_label, tbuf);
    }
    if (strcmp(dbuf, ls->date_text) != 0) {
        snprintf(ls->date_text, sizeof(ls->date_text), "%s", dbuf);
        lv_label_set_text(ls->date_label, dbuf);
    }
}

LockScreen *lockscreen_create(lv_obj_t *parent, const UiFonts *fonts,
                              const LockScreenHooks *hooks) {
    if (!parent || !fonts) return NULL;
    LockScreen *ls = calloc(1, sizeof(*ls));
    if (!ls) return NULL;
    ls->fonts = fonts;
    if (hooks) ls->hooks = *hooks;

    lv_obj_t *ov = ui_obj_new(parent, 0, 0, UI_SCREEN_W, UI_CONTENT_H);
    lv_obj_set_style_bg_opa(ov, LV_OPA_TRANSP, 0);
    lv_obj_set_clickable(ov, true);
    ui_mark_interactive(ov);
    ls->overlay = ov;

    ls->top_pane = ui_obj_new(ov, 0, 0, UI_SCREEN_W, LOCK_SPLIT_Y);
    lv_obj_set_style_bg_color(ls->top_pane, C_BG, 0);
    lv_obj_set_style_bg_opa(ls->top_pane, LV_OPA_COVER, 0);
    lv_obj_set_clickable(ls->top_pane, false);

    ls->bot_pane = ui_obj_new(ov, 0, LOCK_SPLIT_Y, UI_SCREEN_W, LOCK_BOT_H);
    lv_obj_set_style_bg_color(ls->bot_pane, C_BG, 0);
    lv_obj_set_style_bg_opa(ls->bot_pane, LV_OPA_COVER, 0);
    lv_obj_set_clickable(ls->bot_pane, false);

    int top_y = 36 + UI_PANEL_EXTRA / 4;
    ls->time_label = ui_label_new(ls->top_pane, "--:--", fonts->text_xl, C_STRONG, 0, top_y);
    lv_obj_set_width(ls->time_label, UI_SCREEN_W);
    lv_obj_set_style_text_align(ls->time_label, LV_TEXT_ALIGN_CENTER, 0);

    ls->date_label = ui_label_new(ls->top_pane, "", fonts->text_base, C_MUTED, 0, top_y + 58);
    lv_obj_set_width(ls->date_label, UI_SCREEN_W);
    lv_obj_set_style_text_align(ls->date_label, LV_TEXT_ALIGN_CENTER, 0);

    int date_bottom = top_y + 84;
    int cover_y = date_bottom + (LOCK_SPLIT_Y - date_bottom - LOCK_COVER_SZ) / 2;
    int cover_x = (UI_SCREEN_W - LOCK_COVER_SZ) / 2;
    ls->cover_frame = ui_obj_new(ls->top_pane, cover_x, cover_y, LOCK_COVER_SZ, LOCK_COVER_SZ);
    lv_obj_set_style_bg_color(ls->cover_frame, C_ART_BG, 0);
    lv_obj_set_style_bg_opa(ls->cover_frame, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ls->cover_frame, 8, 0);
    lv_obj_set_style_clip_corner(ls->cover_frame, true, 0);

    ls->cover_ph = lv_image_create(ls->cover_frame);
    lv_image_set_src(ls->cover_ph, &note_icon_213);
    lv_obj_set_style_image_recolor(ls->cover_ph, C_ART_INK, 0);
    lv_obj_set_style_image_recolor_opa(ls->cover_ph, LV_OPA_COVER, 0);
    int note_sz = LOCK_COVER_SZ * 40 / 84;
    lv_obj_set_size(ls->cover_ph, note_sz, note_sz);
    lv_image_set_inner_align(ls->cover_ph, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_center(ls->cover_ph);

    ls->cover_img = lv_image_create(ls->cover_frame);
    lv_obj_set_pos(ls->cover_img, 0, 0);
    lv_obj_set_size(ls->cover_img, LOCK_COVER_SZ, LOCK_COVER_SZ);
    lv_image_set_inner_align(ls->cover_img, LV_IMAGE_ALIGN_COVER);
    ui_set_hidden(ls->cover_img, 1);

    int track_x = (UI_SCREEN_W - SLIDE_W) / 2;
    int track_y = LOCK_TRACK_Y - LOCK_SPLIT_Y;
    ls->track = ui_obj_new(ls->bot_pane, track_x, track_y, SLIDE_W, SLIDE_H);
    lv_obj_set_style_bg_color(ls->track, C_ELEV, 0);
    lv_obj_set_style_bg_opa(ls->track, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ls->track, 1, 0);
    lv_obj_set_style_border_color(ls->track, C_LINE, 0);
    lv_obj_set_style_border_opa(ls->track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ls->track, SLIDE_H / 2, 0);
    lv_obj_set_clickable(ls->track, true);
    ui_mark_interactive(ls->track);

    ls->hint_label = ui_label_new(ls->track, TR(STR_LOCK_SLIDE_UNLOCK),
                                  fonts->text_base, C_DIM, 64, 18);
    lv_obj_set_width(ls->hint_label, SLIDE_W - 88);
    lv_obj_set_style_text_align(ls->hint_label, LV_TEXT_ALIGN_CENTER, 0);

    ls->thumb = ui_obj_new(ls->track, SLIDE_PAD, SLIDE_PAD,
                           SLIDE_THUMB_SZ, SLIDE_THUMB_SZ);
    lv_obj_set_style_bg_color(ls->thumb, C_STRONG, 0);
    lv_obj_set_style_bg_opa(ls->thumb, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ls->thumb, SLIDE_THUMB_SZ / 2, 0);
    lv_obj_set_clickable(ls->thumb, false);

    lv_obj_t *arrow = ui_label_new(ls->thumb, LV_SYMBOL_RIGHT, fonts->icon_md,
                                   C_BG, 0, 0);
    lv_obj_center(arrow);

    lv_obj_add_event_cb(ls->track, track_input_cb, LV_EVENT_PRESSED, ls);
    lv_obj_add_event_cb(ls->track, track_input_cb, LV_EVENT_PRESSING, ls);
    lv_obj_add_event_cb(ls->track, track_input_cb, LV_EVENT_RELEASED, ls);
    lv_obj_add_event_cb(ls->track, track_input_cb, LV_EVENT_PRESS_LOST, ls);

    ls->thumb_x = SLIDE_PAD;
    ui_set_hidden(ov, 1);
    return ls;
}

void lockscreen_show(LockScreen *ls) {
    if (!ls) return;
    cleanup_unlock_anim(ls);
    reset_slider(ls, 0);
    refresh_clock(ls);
    ls->visible = 1;
    ui_set_hidden(ls->overlay, 0);
    lv_obj_move_foreground(ls->overlay);
    LOG_I("ui", "lockscreen show\n");
}

void lockscreen_hide(LockScreen *ls) {
    if (!ls || !ls->visible) return;
    cleanup_unlock_anim(ls);
    lv_anim_delete(ls, thumb_snap_anim_cb);
    ls->dragging = 0;
    ls->visible = 0;
    ui_set_hidden(ls->overlay, 1);
    LOG_I("ui", "lockscreen hide\n");
}

void lockscreen_raise(LockScreen *ls) {
    if (ls && ls->visible) lv_obj_move_foreground(ls->overlay);
}

int lockscreen_is_open(const LockScreen *ls) {
    return ls && ls->visible;
}

void lockscreen_tick(LockScreen *ls) {
    if (!ls || !ls->visible) return;
    refresh_clock(ls);
}

void lockscreen_set_cover_dsc(LockScreen *ls, const lv_image_dsc_t *dsc) {
    if (!ls || !ls->cover_img) return;
    if (!dsc) {
        lv_image_set_src(ls->cover_img, NULL);
        ui_set_hidden(ls->cover_img, 1);
        ui_set_hidden(ls->cover_ph, 0);
        return;
    }
    lv_image_set_src(ls->cover_img, dsc);
    ui_set_hidden(ls->cover_img, 0);
    ui_set_hidden(ls->cover_ph, 1);
}

void lockscreen_destroy(LockScreen *ls) {
    if (!ls) return;
    cleanup_unlock_anim(ls);
    lv_anim_delete(ls, thumb_snap_anim_cb);
    if (ls->cover_img) lv_image_set_src(ls->cover_img, NULL);
    if (ls->overlay) lv_obj_delete(ls->overlay);
    free(ls);
}
