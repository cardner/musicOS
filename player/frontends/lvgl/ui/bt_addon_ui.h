/* bt_addon_ui.h - global on-device confirmation modal for codec addon drop-ins.
 *
 * Shown over the active shell content whenever musicosd detects a pending
 * `/contents/musicOS/addons/bluealsa.tar.gz` (install) or `bluealsa.remove`
 * (uninstall) drop-in.  Requires explicit choice between continuing
 * (install/uninstall) and cancelling + deleting the drop-in file.
 */
#ifndef PLAYER_UI_BT_ADDON_UI_H
#define PLAYER_UI_BT_ADDON_UI_H

#include "lvgl/lvgl.h"
#include "frontends/lvgl/ui/ui_fonts.h"

#include <stdint.h>

typedef struct BtAddonUI BtAddonUI;

typedef void (*BtAddonDecideFn)(void *ctx, const char *action, int confirm);

BtAddonUI *bt_addon_ui_create(lv_obj_t *parent, const UiFonts *fonts,
                              BtAddonDecideFn on_decide, void *ctx);
void bt_addon_ui_show(BtAddonUI *u, const char *action, const char *file,
                      int64_t size);
void bt_addon_ui_hide(BtAddonUI *u);
int bt_addon_ui_is_open(const BtAddonUI *u);
void bt_addon_ui_destroy(BtAddonUI *u);

#endif /* PLAYER_UI_BT_ADDON_UI_H */
