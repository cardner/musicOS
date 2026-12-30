/* sort_menu.c - the dropdown in the header of the artist lists.
 *
 * The button shows the current choice; the menu under it lists all of them in
 * rows sized for a finger.  A new choice needs an entry in ArtistList, a label
 * here and a stored name in app_peripherals.c.
 *
 * The menu is plain LVGL: browser_gpu_sync() keeps the row scene off while
 * `sort_open` is set.
 */
#include "frontends/lvgl/browser/internal.h"
#include "frontends/lvgl/app/display_lvgl.h"

#define EDGE    12
#define BTN_W   206
#define BTN_H   60
#define BTN_X   (UI_SCREEN_W - EDGE - BTN_W)
#define BTN_Y   ((UI_HEADER_H - BTN_H) / 2)
#define MENU_W  300
#define ITEM_H  84
#define TITLE_X 60
#define TITLE_W 360

static const char *option_label(int option) {
    switch (option) {
    case ARTIST_LIST_TRACK_ARTIST: return TR(STR_BR_BY_ARTIST);
    default:                       return TR(STR_BR_BY_ALBUM_ARTIST);
    }
}

static int page_has_sort(const BrowserUI *b) {
    return b->page.type == BP_LIB_ARTISTS ||
           b->page.type == BP_LIB_HIRES_ARTISTS;
}

static void rebuild(BrowserUI *b) {
    /* The GPU scene keeps its own row count and header picture; it restarts
     * from the new page on the next poll. */
    browser_gpu_stop(b);
    b->page.scroll_y = 0;
    build_page(b);
    display_force_redraw();
}

void browser_ui_artist_list_changed(BrowserUI *b) {
    if (!b || !b->visible) return;
    switch (b->page.type) {
    case BP_LIB_ROOT:
    case BP_LIB_HIRES:
    case BP_LIB_ARTISTS:
    case BP_LIB_HIRES_ARTISTS:
        rebuild(b);
        break;
    default:   /* read again when such a page is built next */
        break;
    }
}

int sort_menu_close(BrowserUI *b) {
    if (!b->sort_open) return 0;
    b->sort_open = 0;
    ui_set_hidden(b->sort_scrim, 1);
    return 1;
}

static void scrim_cb(lv_event_t *e) {
    sort_menu_close(lv_event_get_user_data(e));
}

static void button_cb(lv_event_t *e) {
    BrowserUI *b = lv_event_get_user_data(e);
    if (sort_menu_close(b)) return;
    if (ui_transition_busy() || !page_has_sort(b)) return;
    letters_close(b);
    for (int i = 0; i < ARTIST_LIST_COUNT; i++) {
        int on = i == b->artist_list;
        lv_obj_t *label = lv_obj_get_child(b->sort_item[i], 0);
        ui_label_set_if_changed(label, option_label(i));
        lv_obj_set_style_text_color(label, on ? C_ACCENT : C_STRONG, 0);
        ui_set_hidden(lv_obj_get_child(b->sort_item[i], 1), !on);
    }
    b->sort_open = 1;
    ui_set_hidden(b->sort_scrim, 0);
    lv_obj_move_foreground(b->sort_scrim);
    browser_gpu_stop(b);
}

static void item_cb(lv_event_t *e) {
    BrowserUI *b = lv_event_get_user_data(e);
    int option = (int)(intptr_t)lv_obj_get_user_data(
        lv_event_get_current_target_obj(e));
    sort_menu_close(b);
    if (ui_transition_busy() || option == b->artist_list) return;
    b->artist_list = option;
    if (b->hooks.set_artist_list)
        b->hooks.set_artist_list(b->hooks.ctx, option);
    rebuild(b);
}

static void style_box(lv_obj_t *obj, int radius) {
    lv_obj_set_style_bg_color(obj, C_ELEV, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, C_LINE, 0);
    lv_obj_set_style_radius(obj, radius, 0);
}

void sort_menu_create(BrowserUI *b) {
    b->sort_btn = ui_obj_new(b->header, BTN_X, BTN_Y, BTN_W, BTN_H);
    style_box(b->sort_btn, 14);
    lv_obj_add_flag(b->sort_btn, LV_OBJ_FLAG_CLICKABLE);
    /* The whole corner of the header answers, not just the drawn box. */
    lv_obj_set_ext_click_area(b->sort_btn, ui_sz(EDGE));
    ui_mark_interactive(b->sort_btn);
    ui_style_pressed(b->sort_btn, C_HOVER);
    lv_obj_add_event_cb(b->sort_btn, button_cb, LV_EVENT_CLICKED, b);
    b->sort_label = ui_label_new(b->sort_btn, "", b->fonts->text_base,
                                 C_STRONG, 0, 0);
    lv_obj_align(b->sort_label, LV_ALIGN_LEFT_MID, ui_sz(16), 0);
    lv_obj_align(ui_label_new(b->sort_btn, LV_SYMBOL_DOWN, ui_icon(20),
                              C_MUTED, 0, 0),
                 LV_ALIGN_RIGHT_MID, -ui_sz(14), 0);

    b->sort_scrim = ui_obj_new(b->overlay, 0, UI_HEADER_H, UI_SCREEN_W,
                               UI_BODY_H);
    lv_obj_set_style_bg_color(b->sort_scrim, C_SCRIM, 0);
    lv_obj_set_style_bg_opa(b->sort_scrim, LV_OPA_50, 0);
    lv_obj_add_flag(b->sort_scrim, LV_OBJ_FLAG_CLICKABLE);
    ui_mark_interactive(b->sort_scrim);
    lv_obj_add_event_cb(b->sort_scrim, scrim_cb, LV_EVENT_CLICKED, b);

    lv_obj_t *menu = ui_obj_new(b->sort_scrim, UI_SCREEN_W - EDGE - MENU_W, 6,
                                MENU_W, ARTIST_LIST_COUNT * ITEM_H + 2);
    style_box(menu, 14);
    lv_obj_set_style_clip_corner(menu, true, 0);
    for (int i = 0; i < ARTIST_LIST_COUNT; i++) {
        lv_obj_t *item = ui_obj_new(menu, 0, i * ITEM_H, MENU_W - 2, ITEM_H);
        lv_obj_set_user_data(item, (void *)(intptr_t)i);
        lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
        ui_mark_interactive(item);
        ui_style_pressed(item, C_HOVER);
        lv_obj_add_event_cb(item, item_cb, LV_EVENT_CLICKED, b);
        lv_obj_align(ui_label_new(item, "", b->fonts->text_lg, C_STRONG, 0, 0),
                     LV_ALIGN_LEFT_MID, ui_sz(20), 0);
        lv_obj_align(ui_label_new(item, LV_SYMBOL_OK, ui_icon(24), C_ACCENT,
                                  0, 0),
                     LV_ALIGN_RIGHT_MID, -ui_sz(20), 0);
        if (i) {
            lv_obj_t *line = ui_obj_new(menu, 20, i * ITEM_H, MENU_W - 42, 1);
            lv_obj_set_style_bg_color(line, C_LINE, 0);
            lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
        }
        b->sort_item[i] = item;
    }
    ui_set_hidden(b->sort_scrim, 1);
}

void sort_menu_update(BrowserUI *b) {
    int show = page_has_sort(b);
    if (b->hooks.get_artist_list)
        b->artist_list = b->hooks.get_artist_list(b->hooks.ctx);
    sort_menu_close(b);
    ui_set_hidden(b->sort_btn, !show);
    lv_obj_set_width(b->title, ui_sz(show ? BTN_X - TITLE_X - 6 : TITLE_W));
    if (show)
        ui_label_set_if_changed(b->sort_label, option_label(b->artist_list));
}
