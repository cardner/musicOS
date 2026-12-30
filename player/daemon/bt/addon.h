/* daemon/bt/addon.h - interactive confirmation guard for BlueALSA codec addons.
 *
 * Security invariant (RFC-0003):
 *   Drop-in files under /contents/musicOS/addons/ (`bluealsa.tar.gz` or
 *   `bluealsa.remove`) are NEVER executed or even decompressed/parsed by
 *   S41bluealsa on boot.  Instead, the daemon detects their presence using
 *   lstat() only, surfaces a pending confirmation request to the primary UI,
 *   and acts only after explicit on-device user confirmation:
 *     - confirm == 1: spawns S41bluealsa `apply-install` / `apply-remove`
 *       asynchronously and reaps it on the daemon poll loop.
 *     - confirm == 0: unlinks the pending drop-in file without modifying the
 *       installed addon or invoking any helper script.
 *
 * Threading: daemon main thread only (daemon_poll.c and rpc_bt.c).
 */
#ifndef PLAYER_DAEMON_BT_ADDON_H
#define PLAYER_DAEMON_BT_ADDON_H

#include <stddef.h>
#include <stdint.h>

typedef enum BtAddonAction {
    BT_ADDON_NONE = 0,
    BT_ADDON_INSTALL = 1,
    BT_ADDON_REMOVE = 2,
} BtAddonAction;

typedef struct BtAddonSnapshot {
    BtAddonAction pending;
    char file[64];       /* "bluealsa.tar.gz" | "bluealsa.remove" | "" */
    int64_t size;        /* byte size for install drop-in, 0 otherwise */
    int busy;            /* 1 while apply-install / apply-remove is running */
    char result[16];     /* "none"|"installed"|"removed"|"discarded"|"failed" */
    int result_seq;      /* monotonic counter incremented on each completion */
    char error[128];     /* short rejection/failure detail when result=failed */
} BtAddonSnapshot;

const char *bt_addon_action_name(BtAddonAction a);
int bt_addon_action_parse(const char *name, BtAddonAction *out);

/* Copy current drop-in state.  If not yet scanned and not busy, performs a
 * lightweight lstat() scan so the first bt.get after boot sees pending files. */
void bt_addon_snapshot(BtAddonSnapshot *out);

/* Poll for child completion (every tick) and scan drop-in directory (when
 * scan_fs != 0 and !ums_active).  Returns 1 if any visible field changed.
 * Sets *woke_prompt = 1 when a new pending install/remove request appears. */
int bt_addon_tick(int ums_active, int scan_fs, int *woke_prompt);

/* Execute user decision for the currently pending drop-in request.
 *   confirm == 1 -> spawn S41bluealsa apply-install / apply-remove
 *   confirm == 0 -> unlink drop-in file without installing/uninstalling
 * Returns 0 on success, -EBUSY if busy, -ENOENT if no matching pending file,
 * or -EIO on unlink/spawn failure. */
int bt_addon_decide(BtAddonAction action, int confirm,
                    char *err_buf, size_t err_cap);

/* Reset state (for unit tests). */
void bt_addon_reset(void);

#endif /* PLAYER_DAEMON_BT_ADDON_H */
