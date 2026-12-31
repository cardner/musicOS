/* library/returning.c - what a scan needs to know when a card comes back.
 *
 * A root that leaves (USB storage, unmount) keeps its rows, see
 * library_drop_root().  Its files may have changed on a computer meanwhile.
 */
#include "daemon/library/internal.h"

#include <string.h>

void library_note_returned(sqlite3 *db, int root_id) {
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db,
        "SELECT 1 FROM roots r WHERE r.id=? AND r.present=0"
        " AND EXISTS(SELECT 1 FROM tracks t WHERE t.root_id=r.id)",
        -1, &st, NULL) != SQLITE_OK) return;
    sqlite3_bind_int(st, 1, root_id);
    if (sqlite3_step(st) == SQLITE_ROW) g_lib.root_returned = 1;
    sqlite3_finalize(st);
}

int library_take_root_returned(void) {
    int returned = g_lib.root_returned;
    g_lib.root_returned = 0;
    return returned;
}

/* A song that did not change can still get or lose the cover.jpg beside it. */
void folder_cover_bind(sqlite3_stmt *st, int col, const char *path, FolderCover *fc) {
    const char *slash = strrchr(path, '/');
    size_t n = slash ? (size_t)(slash - path) : 0;
    if (n >= sizeof(fc->dir)) n = sizeof(fc->dir) - 1;
    if (!n || strncmp(fc->dir, path, n) || fc->dir[n]) {
        memcpy(fc->dir, path, n);
        fc->dir[n] = 0;
        sibling_cover(path, fc->cover, sizeof(fc->cover));
    }
    if (fc->cover[0]) sqlite3_bind_text(st, col, fc->cover, -1, SQLITE_TRANSIENT);
    else sqlite3_bind_null(st, col);
}
