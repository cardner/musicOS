/* daemon/bt/addon.c - drop-in codec addon detection and confirmed execution.
 *
 * See daemon/bt/addon.h for the security contract.  Pre-confirmation scanning
 * strictly uses lstat() and never reads or parses archive contents.
 */
#define _GNU_SOURCE
#include "daemon/bt/addon.h"
#include "shared/fsutil.h"
#include "shared/log.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef MUSICOS_WASM
#include <sys/wait.h>
#endif

#define ADDON_FILE_INSTALL "bluealsa.tar.gz"
#define ADDON_FILE_REMOVE  "bluealsa.remove"

typedef struct {
    int scanned;
    BtAddonAction pending;
    char file[64];
    int64_t size;
    int busy;
    BtAddonAction busy_action;
    pid_t child_pid;
    char result[16];
    int result_seq;
    char error[128];
} BtAddonState;

static BtAddonState g_addon = {
    .result = "none",
    .child_pid = -1,
};

const char *bt_addon_action_name(BtAddonAction a) {
    switch (a) {
    case BT_ADDON_INSTALL: return "install";
    case BT_ADDON_REMOVE:  return "remove";
    default:               return "none";
    }
}

int bt_addon_action_parse(const char *name, BtAddonAction *out) {
    if (!name || !out) return -1;
    if (!strcmp(name, "install")) { *out = BT_ADDON_INSTALL; return 0; }
    if (!strcmp(name, "remove"))  { *out = BT_ADDON_REMOVE;  return 0; }
    return -1;
}

static const char *dropin_dir(void) {
    const char *env = getenv("MUSICOS_BT_ADDON_DROPIN_DIR");
    if (env) return env[0] ? env : NULL;
#ifdef MUSICOS_DEVICE
    return "/contents/musicOS/addons";
#else
    return NULL;
#endif
}

static const char *init_script_path(void) {
    const char *env = getenv("MUSICOS_BLUEALSA_INIT_SCRIPT");
    if (env && env[0]) return env;
    return "/etc/init.d/S41bluealsa";
}

static int build_dropin_path(const char *name, char *out, size_t cap) {
    const char *dir = dropin_dir();
    if (!dir || !dir[0] || !name || !name[0]) return -1;
    int n = snprintf(out, cap, "%s/%s", dir, name);
    return (n > 0 && (size_t)n < cap) ? 0 : -1;
}

static void read_reject_log(char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    char path[320];
    if (build_dropin_path(ADDON_FILE_INSTALL ".log", path, sizeof(path)) != 0)
        return;
    char buf[192];
    if (fsutil_read_text(path, buf, sizeof(buf)) <= 0) return;
    char *nl = strchr(buf, '\n');
    if (nl) *nl = 0;
    const char *s = buf;
    if (!strncmp(s, "rejected:", 9)) {
        s += 9;
        while (*s == ' ' || *s == '\t') s++;
    }
    snprintf(out, cap, "%s", s);
}

static int scan_dropin_locked(int *woke_prompt) {
    if (woke_prompt) *woke_prompt = 0;
    g_addon.scanned = 1;

    BtAddonAction next_act = BT_ADDON_NONE;
    const char *next_file = "";
    int64_t next_size = 0;

    char path[320];
    struct stat st;
    if (build_dropin_path(ADDON_FILE_REMOVE, path, sizeof(path)) == 0 &&
        lstat(path, &st) == 0) {
        next_act = BT_ADDON_REMOVE;
        next_file = ADDON_FILE_REMOVE;
        next_size = 0;
    } else if (build_dropin_path(ADDON_FILE_INSTALL, path, sizeof(path)) == 0 &&
               lstat(path, &st) == 0) {
        next_act = BT_ADDON_INSTALL;
        next_file = ADDON_FILE_INSTALL;
        next_size = S_ISREG(st.st_mode) ? (int64_t)st.st_size : 0;
    }

    int changed = (next_act != g_addon.pending) ||
                  (strcmp(next_file, g_addon.file) != 0) ||
                  (next_size != g_addon.size);
    if (changed) {
        BtAddonAction prev = g_addon.pending;
        g_addon.pending = next_act;
        snprintf(g_addon.file, sizeof(g_addon.file), "%s", next_file);
        g_addon.size = next_size;
        if (next_act != BT_ADDON_NONE && next_act != prev) {
            if (woke_prompt) *woke_prompt = 1;
            LOG_I("bt-addon", "detected pending %s drop-in: %s (%lld bytes)\n",
                  bt_addon_action_name(next_act), g_addon.file,
                  (long long)g_addon.size);
        }
    }
    return changed;
}

static int reap_child(void) {
#ifdef MUSICOS_WASM
    return 0;
#else
    if (!g_addon.busy || g_addon.child_pid <= 0) return 0;
    int status = 0;
    pid_t r = waitpid(g_addon.child_pid, &status, WNOHANG);
    if (r == 0) return 0;
    if (r < 0 && errno == EINTR) return 0;

    int ok = (r > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    BtAddonAction act = g_addon.busy_action;
    g_addon.child_pid = -1;
    g_addon.busy = 0;
    g_addon.busy_action = BT_ADDON_NONE;
    g_addon.error[0] = 0;

    if (ok) {
        snprintf(g_addon.result, sizeof(g_addon.result), "%s",
                 act == BT_ADDON_REMOVE ? "removed" : "installed");
        LOG_I("bt-addon", "%s completed successfully\n",
              bt_addon_action_name(act));
    } else {
        snprintf(g_addon.result, sizeof(g_addon.result), "failed");
        if (act == BT_ADDON_INSTALL) read_reject_log(g_addon.error, sizeof(g_addon.error));
        if (!g_addon.error[0])
            snprintf(g_addon.error, sizeof(g_addon.error),
                     act == BT_ADDON_REMOVE ? "uninstall failed"
                                            : "install failed");
        LOG_I("bt-addon", "%s failed: %s\n",
              bt_addon_action_name(act), g_addon.error);
    }
    g_addon.result_seq++;
    return 1;
#endif
}

int bt_addon_tick(int ums_active, int scan_fs, int *woke_prompt) {
    if (woke_prompt) *woke_prompt = 0;
    int changed = reap_child();
    if (!g_addon.busy && !ums_active && (scan_fs || changed || !g_addon.scanned)) {
        int woke = 0;
        if (scan_dropin_locked(&woke)) changed = 1;
        if (woke && woke_prompt) *woke_prompt = 1;
    }
    return changed;
}

void bt_addon_snapshot(BtAddonSnapshot *out) {
    if (!out) return;
    if (!g_addon.scanned && !g_addon.busy)
        (void)scan_dropin_locked(NULL);
    memset(out, 0, sizeof(*out));
    out->pending = g_addon.pending;
    snprintf(out->file, sizeof(out->file), "%s", g_addon.file);
    out->size = g_addon.size;
    out->busy = g_addon.busy;
    snprintf(out->result, sizeof(out->result), "%s",
             g_addon.result[0] ? g_addon.result : "none");
    out->result_seq = g_addon.result_seq;
    snprintf(out->error, sizeof(out->error), "%s", g_addon.error);
}

int bt_addon_decide(BtAddonAction action, int confirm,
                    char *err_buf, size_t err_cap) {
    if (err_buf && err_cap) err_buf[0] = 0;
    if (action != BT_ADDON_INSTALL && action != BT_ADDON_REMOVE) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "invalid addon action");
        return -EINVAL;
    }
    if (g_addon.busy) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "addon operation already in progress");
        return -EBUSY;
    }

    /* Refresh before checking so a file removed externally is noticed cleanly. */
    (void)scan_dropin_locked(NULL);
    if (g_addon.pending != action) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "no matching pending addon request");
        return -ENOENT;
    }

    const char *fname = (action == BT_ADDON_REMOVE) ? ADDON_FILE_REMOVE
                                                    : ADDON_FILE_INSTALL;
    char path[320];
    if (build_dropin_path(fname, path, sizeof(path)) != 0) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "drop-in directory unavailable");
        return -ENOENT;
    }

    if (!confirm) {
        if (unlink(path) != 0) {
            if ((errno == EISDIR || errno == EPERM) && rmdir(path) == 0) {
                /* Removed empty directory named like drop-in flag. */
            } else if (errno != ENOENT) {
                int saved = errno;
                if (err_buf && err_cap)
                    snprintf(err_buf, err_cap, "failed to delete %s: %s",
                             fname, strerror(saved));
                return -EIO;
            }
        }
        LOG_I("bt-addon", "user cancelled %s and deleted %s\n",
              bt_addon_action_name(action), path);
        g_addon.error[0] = 0;
        snprintf(g_addon.result, sizeof(g_addon.result), "discarded");
        g_addon.result_seq++;
        (void)scan_dropin_locked(NULL);
        return 0;
    }

    const char *script = init_script_path();
    if (!script || access(script, X_OK) != 0) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "addon script not executable");
        snprintf(g_addon.result, sizeof(g_addon.result), "failed");
        snprintf(g_addon.error, sizeof(g_addon.error),
                 "addon script not executable");
        g_addon.result_seq++;
        return -EIO;
    }

    const char *subcmd = (action == BT_ADDON_REMOVE) ? "apply-remove"
                                                     : "apply-install";
    char *argv[] = { (char *)script, (char *)subcmd, NULL };
    pid_t pid = proc_spawn(script, argv, PROC_SPAWN_QUIET);
    if (pid <= 0) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "failed to launch %s", subcmd);
        snprintf(g_addon.result, sizeof(g_addon.result), "failed");
        snprintf(g_addon.error, sizeof(g_addon.error),
                 "failed to launch addon script");
        g_addon.result_seq++;
        return -EIO;
    }

    LOG_I("bt-addon", "user confirmed %s -> spawned %s %s (pid=%d)\n",
          bt_addon_action_name(action), script, subcmd, (int)pid);
    g_addon.child_pid = pid;
    g_addon.busy = 1;
    g_addon.busy_action = action;
    g_addon.pending = BT_ADDON_NONE;
    g_addon.file[0] = 0;
    g_addon.size = 0;
    g_addon.error[0] = 0;
    return 0;
}

void bt_addon_reset(void) {
#ifndef MUSICOS_WASM
    if (g_addon.busy && g_addon.child_pid > 0)
        (void)waitpid(g_addon.child_pid, NULL, WNOHANG);
#endif
    memset(&g_addon, 0, sizeof(g_addon));
    snprintf(g_addon.result, sizeof(g_addon.result), "none");
    g_addon.child_pid = -1;
}
