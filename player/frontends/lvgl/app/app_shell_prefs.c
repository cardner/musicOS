/* app_shell_prefs.c - the shell's own preferences, saved by the service: lock
 * screen, battery percentage and the grouping of the artist lists. */
#include "frontends/lvgl/app/app_peripherals.h"
#include "frontends/lvgl/browser/browser.h"

#include <stdio.h>
#include <string.h>

#include "musicos_frontend/mf.h"
#include "musicos_frontend/mf_commands.h"
#include "musicos_frontend/mf_prefs.h"
#include "frontends/lvgl/page/statusbar.h"
#include "frontends/lvgl/ui/gpu_home.h"
#include "frontends/lvgl/ui/ui.h"
#define SHELL_PREFS_NS "shell"

/* Stored names and settings-page labels, in ArtistList order. */
static const char *const k_artist_list_vals[ARTIST_LIST_COUNT] = {
    "album_artist", "artist",
};
static const char *const k_artist_list_labels[ARTIST_LIST_COUNT] = {
    "Album Artist", "Artist",
};

static int artist_list_of(const MfPrefSnapshot *snap) {
    const char *val = mf_pref_get_str(snap, "artist_list", "");
    for (int i = 0; i < ARTIST_LIST_COUNT; i++)
        if (!strcmp(val, k_artist_list_vals[i])) return i;
    return ARTIST_LIST_ALBUM_ARTIST;
}

void periph_shell_prefs_register(PlayerUI *ui) {
    if (!ui || !ui->mf) return;
    MfPrefItemDesc items[3];
    memset(items, 0, sizeof(items));
    items[0].key = "lockscreen";
    items[0].title = "Lock Screen on Wake";
    items[0].group = "Display";
    items[0].type = MF_PREF_BOOL;
    items[0].def_bool = true;
    items[1].key = "battery_pct";
    items[1].title = "Show Battery Percentage";
    items[1].group = "Power";
    items[1].type = MF_PREF_BOOL;
    items[1].def_bool = true;
    items[2].key = "artist_list";
    items[2].title = "List Artists by";
    items[2].group = "Library";
    items[2].type = MF_PREF_ENUM;
    items[2].def_str = k_artist_list_vals[ARTIST_LIST_ALBUM_ARTIST];
    items[2].enum_values = k_artist_list_vals;
    items[2].enum_labels = k_artist_list_labels;
    items[2].enum_count = ARTIST_LIST_COUNT;
    MfOpId op = 0;
    (void)mf_cmd_frontend_settings_register(ui->mf, SHELL_PREFS_NS,
                                            "musicOS Shell", items, 3, &op);
}

void periph_shell_prefs_sync(PlayerUI *ui) {
    if (!ui || !ui->mf) return;
    const MfPrefSnapshot *snap = mf_frontend_prefs_view(ui->mf);
    if (!snap || strcmp(snap->ns, SHELL_PREFS_NS) != 0) return;
    ui->lockscreen_enabled = mf_pref_get_bool(snap, "lockscreen", true) ? 1 : 0;
    ui->battery_pct_visible = mf_pref_get_bool(snap, "battery_pct", true) ? 1 : 0;
    int list = artist_list_of(snap);
    if (list != ui->artist_list) {
        ui->artist_list = list;
        browser_ui_artist_list_changed(ui->browser);
    }
    statusbar_set_battery_pct_visible(ui->statusbar, ui->battery_pct_visible);
    gpu_home_mark_dirty(GPU_HOME_DIRTY_STATUS);
    player_ui_statusbar_dirty();
}

static int shell_pref_set_bool(PlayerUI *ui, const char *key, int on) {
    if (!ui || !ui->mf || !key) return -1;
    MfPrefEntry e;
    memset(&e, 0, sizeof(e));
    snprintf(e.key, sizeof(e.key), "%s", key);
    e.val.type = MF_PREF_BOOL;
    e.val.bval = on != 0;
    MfOpId op = 0;
    return mf_cmd_frontend_prefs_set(ui->mf, SHELL_PREFS_NS, &e, 1, &op) == MF_OK
               ? 1 : -1;
}

int periph_lockscreen_get(PlayerUI *ui) {
    return ui ? (ui->lockscreen_enabled ? 1 : 0) : 1;
}

int periph_lockscreen_set(PlayerUI *ui, int on) {
    int want = on ? 1 : 0;
    if (shell_pref_set_bool(ui, "lockscreen", want) < 0) return -1;
    ui->lockscreen_enabled = want;
    return 1;
}

int periph_battery_pct_get(PlayerUI *ui) {
    return ui ? (ui->battery_pct_visible ? 1 : 0) : 1;
}

int periph_battery_pct_set(PlayerUI *ui, int on) {
    int want = on ? 1 : 0;
    if (shell_pref_set_bool(ui, "battery_pct", want) < 0) return -1;
    ui->battery_pct_visible = want;
    statusbar_set_battery_pct_visible(ui->statusbar, want);
    gpu_home_mark_dirty(GPU_HOME_DIRTY_STATUS);
    player_ui_statusbar_dirty();
    return 1;
}

int periph_artist_list_get(PlayerUI *ui) {
    return ui ? ui->artist_list : ARTIST_LIST_ALBUM_ARTIST;
}

/* The list on screen changes even if the choice cannot be saved right now. */
void periph_artist_list_set(PlayerUI *ui, int list) {
    if (!ui || list < 0 || list >= ARTIST_LIST_COUNT) return;
    ui->artist_list = list;
    if (!ui->mf) return;
    MfPrefEntry e;
    memset(&e, 0, sizeof(e));
    snprintf(e.key, sizeof(e.key), "artist_list");
    e.val.type = MF_PREF_ENUM;
    snprintf(e.val.sval, sizeof(e.val.sval), "%s", k_artist_list_vals[list]);
    MfOpId op = 0;
    (void)mf_cmd_frontend_prefs_set(ui->mf, SHELL_PREFS_NS, &e, 1, &op);
}
