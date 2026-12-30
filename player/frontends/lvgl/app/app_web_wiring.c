/* app_web_wiring.c - the Settings > Web & Sync page hooks (settings/page_web.c,
 * page_web_sync.c), passed on to the service by app_peripherals.c. */
#include "frontends/lvgl/app/app_ports_internal.h"
#include "frontends/lvgl/app/app_peripherals.h"
#include "frontends/lvgl/ui/ui_internal.h"

void settings_get_web_cb(void *ctx, SettingsWebStatus *st) {
    periph_web_status((PlayerUI *)ctx, st);
}

int settings_web_set_mode_cb(void *ctx, const char *mode) {
    return periph_web_cmd((PlayerUI *)ctx, 0, mode, 0);
}

int settings_web_set_high_sec_cb(void *ctx, int on) {
    return periph_web_cmd((PlayerUI *)ctx, 1, NULL, on);
}

int settings_web_pair_start_cb(void *ctx) {
    return periph_web_cmd((PlayerUI *)ctx, 2, NULL, 0);
}

int settings_web_pair_stop_cb(void *ctx) {
    return periph_web_cmd((PlayerUI *)ctx, 3, NULL, 0);
}

int settings_web_revoke_all_cb(void *ctx) {
    return periph_web_cmd((PlayerUI *)ctx, 4, NULL, 0);
}

int settings_web_sync_cb(void *ctx, const char *host_id) {
    return periph_web_cmd((PlayerUI *)ctx, 5, host_id, 0);
}
