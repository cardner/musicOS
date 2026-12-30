/* settings/page_accent.c - Settings > Display > Accent Color.
 *
 * One row per UiAccent, each with a swatch in the shade the active
 * (dark or light) table would use.  Picking one writes theme.conf and restarts
 * the UI, like the Light Theme switch: widgets copy their colours when they
 * are created.  musicosd is a separate process, so playback carries on.
 */
#include "frontends/lvgl/settings/internal.h"
#include "frontends/lvgl/app/app_runtime.h"

#include <stdio.h>

#define ROW_H    72    /* all nine fit without scrolling */
#define SWATCH   32

static const UiStrId k_name_ids[UI_ACCENT_COUNT] = {
    [UI_ACCENT_AMBER] = STR_SET_ACCENT_AMBER,
    [UI_ACCENT_ORANGE] = STR_SET_ACCENT_ORANGE,
    [UI_ACCENT_YELLOW] = STR_SET_ACCENT_YELLOW,
    [UI_ACCENT_GREEN] = STR_SET_ACCENT_GREEN,
    [UI_ACCENT_TEAL] = STR_SET_ACCENT_TEAL,
    [UI_ACCENT_BLUE] = STR_SET_ACCENT_BLUE,
    [UI_ACCENT_VIOLET] = STR_SET_ACCENT_VIOLET,
    [UI_ACCENT_ROSE] = STR_SET_ACCENT_ROSE,
    [UI_ACCENT_CUSTOM] = STR_SET_ACCENT_CUSTOM,
};

int accent_save(SettingsUI *s) {
    char path[320];
    snprintf(path, sizeof(path), "%s/theme.conf", music_config_dir());
    if (ui_theme_save(path) != 0) {
        show_toast(s, TR(STR_SET_TOAST_THEME_ERR));
        return -1;
    }
    show_toast(s, TR(STR_SET_TOAST_ACCENT_OK));
    ui_app_request_restart();
    return 0;
}

static void accent_pick_cb(lv_event_t *e) {
    SettingsUI *s = (SettingsUI *)lv_event_get_user_data(e);
    lv_obj_t *row = lv_event_get_current_target_obj(e);
    if (!s || !row) return;
    UiAccent want = (UiAccent)(intptr_t)lv_obj_get_user_data(row);
    UiAccent old = ui_theme_accent();
    if (want == old) return;
    ui_theme_set_accent(want);
    if (accent_save(s) != 0) ui_theme_set_accent(old);
}

int accent_add_row(SettingsUI *s, int y) {
    SettingsRow r = add_row(s, y, 84, LV_SYMBOL_TINT, TR(STR_SET_PAGE_ACCENT),
                            NULL, TR(k_name_ids[ui_theme_accent()]), 1,
                            nav_row_cb, s);
    lv_obj_set_user_data(r.row, (void *)(intptr_t)PAGE_ACCENT);
    if (r.value) lv_obj_set_style_text_color(r.value, C_ACCENT, 0);
    return y + 84;
}

void build_accent(SettingsUI *s) {
    int y = 12;
    for (int i = 0; i < UI_ACCENT_COUNT; i++) {
        int active = i == (int)ui_theme_accent();
        int custom = i == UI_ACCENT_CUSTOM;   /* opens the picker */
        SettingsRow r = add_row(s, y, ROW_H, NULL, TR(k_name_ids[i]), NULL,
                                NULL, custom,
                                custom ? nav_row_cb : accent_pick_cb, s);
        lv_obj_set_user_data(
            r.row, (void *)(intptr_t)(custom ? (int)PAGE_ACCENT_CUSTOM : i));
        lv_obj_set_x(r.title, 76);
        ui_label_dot(r.title, 320, 34, LV_TEXT_ALIGN_LEFT);
        lv_obj_t *dot = ui_obj_new(r.row, 24, (ROW_H - SWATCH) / 2, SWATCH, SWATCH);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(
            dot, lv_color_hex(ui_theme_accent_rgb((UiAccent)i)), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
        if (active)
            ui_label_new(r.row, LV_SYMBOL_OK, s->fonts->icon_lg, C_ACCENT,
                         custom ? 392 : 424, (ROW_H - 32) / 2);
        y += ROW_H;
    }
    lv_obj_t *note = ui_label_new(s->host, TR(STR_SET_ACCENT_NOTE),
                                  s->fonts->text_xs, C_DIM, 24, y + 12);
    lv_obj_set_width(note, UI_SCREEN_W - 48);
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
}
