/* bt_addon_ui.c - global confirmation modal for BlueALSA codec addon drop-ins. */
#include "frontends/lvgl/ui/bt_addon_ui.h"
#include "frontends/lvgl/ui/ui_dialog.h"
#include "shared/i18n.h"
#include "shared/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct BtAddonUI {
    UiDialog dlg;
    BtAddonDecideFn on_decide;
    void *ctx;
    int visible;
    char action[16];
    char file[64];
    int64_t size;
};

static void format_size(int64_t bytes, char *buf, size_t cap) {
    if (bytes >= 1048576) {
        snprintf(buf, cap, "%.2f MB", (double)bytes / 1048576.0);
    } else if (bytes >= 1024) {
        snprintf(buf, cap, "%.1f KB", (double)bytes / 1024.0);
    } else {
        snprintf(buf, cap, "%lld B", (long long)(bytes > 0 ? bytes : 0));
    }
}

static void decide_and_close(BtAddonUI *u, int confirm) {
    if (!u || !u->visible) return;
    char action[16];
    snprintf(action, sizeof(action), "%s", u->action);
    bt_addon_ui_hide(u);
    if (u->on_decide) u->on_decide(u->ctx, action, confirm);
}

static void cancel_delete_cb(lv_event_t *e) {
    decide_and_close((BtAddonUI *)lv_event_get_user_data(e), 0);
}

static void confirm_cb(lv_event_t *e) {
    decide_and_close((BtAddonUI *)lv_event_get_user_data(e), 1);
}

BtAddonUI *bt_addon_ui_create(lv_obj_t *parent, const UiFonts *fonts,
                              BtAddonDecideFn on_decide, void *ctx) {
    if (!parent || !fonts) return NULL;
    BtAddonUI *u = calloc(1, sizeof(*u));
    if (!u) return NULL;
    u->on_decide = on_decide;
    u->ctx = ctx;

    UiDialogParams p = {
        .title = TR(STR_BT_ADDON_TITLE_INSTALL),
        .cancel_text = TR(STR_BT_ADDON_BTN_CANCEL_DELETE),
        .ok_text = TR(STR_BT_ADDON_BTN_INSTALL),
        .ok_danger = 0,
        .no_scrim_cancel = 1,
        .cancel_cb = cancel_delete_cb,
        .ok_cb = confirm_cb,
        .user = u,
    };
    ui_dialog_create(&u->dlg, parent, fonts, &p);
    /* "Cancel & Delete" fits comfortably with text_sm inside the 168 px button. */
    if (u->dlg.cancel && fonts->text_sm) {
        lv_obj_t *lbl = lv_obj_get_child(u->dlg.cancel, 0);
        if (lbl) lv_obj_set_style_text_font(lbl, fonts->text_sm, 0);
    }
    return u;
}

void bt_addon_ui_show(BtAddonUI *u, const char *action, const char *file,
                      int64_t size) {
    if (!u || !action || !action[0]) return;
    int is_remove = !strcmp(action, "remove");
    const char *fname = (file && file[0]) ? file
                                          : (is_remove ? "bluealsa.remove"
                                                       : "bluealsa.tar.gz");
    if (u->visible && !strcmp(u->action, action) &&
        !strcmp(u->file, fname) && u->size == size)
        return;

    snprintf(u->action, sizeof(u->action), "%s", action);
    snprintf(u->file, sizeof(u->file), "%s", fname);
    u->size = size;
    u->visible = 1;

    const char *title = TR(is_remove ? STR_BT_ADDON_TITLE_REMOVE
                                     : STR_BT_ADDON_TITLE_INSTALL);
    const char *ok_text = TR(is_remove ? STR_BT_ADDON_BTN_REMOVE
                                       : STR_BT_ADDON_BTN_INSTALL);
    ui_dialog_set_buttons(&u->dlg, TR(STR_BT_ADDON_BTN_CANCEL_DELETE),
                          ok_text, is_remove ? 1 : 0);

    char body[384];
    if (is_remove) {
        snprintf(body, sizeof(body), TR(STR_BT_ADDON_BODY_REMOVE_FMT), u->file);
    } else {
        char sz[32];
        format_size(u->size, sz, sizeof(sz));
        snprintf(body, sizeof(body), TR(STR_BT_ADDON_BODY_INSTALL_FMT),
                 u->file, sz);
    }
    ui_dialog_show(&u->dlg, title, body);
    LOG_I("bt-addon", "show confirm modal action=%s file=%s size=%lld\n",
          u->action, u->file, (long long)u->size);
}

void bt_addon_ui_hide(BtAddonUI *u) {
    if (!u || !u->visible) return;
    u->visible = 0;
    u->action[0] = 0;
    u->file[0] = 0;
    u->size = 0;
    ui_dialog_hide(&u->dlg);
    LOG_I("bt-addon", "hide confirm modal\n");
}

int bt_addon_ui_is_open(const BtAddonUI *u) {
    return u && u->visible;
}

void bt_addon_ui_destroy(BtAddonUI *u) {
    if (!u) return;
    if (u->dlg.shade) lv_obj_delete(u->dlg.shade);
    free(u);
}
