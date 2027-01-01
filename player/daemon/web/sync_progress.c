/* daemon/web/sync_progress.c - what a sync app copies to the device now, or
 * did last, as musicos-webd reports it (RFC-0009). */
#include "daemon/web/sync_progress.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char state[16];             /* "" = none */
    char name[128];
    char file[128];
    char folder[128];
    int quiet;
    int files;
    int files_total;            /* totals: 0 = the app did not say */
    long long bytes;
    long long bytes_total;
    long long file_bytes;
    long long file_size;
} SyncProgress;

static SyncProgress g_progress;

static long long count_of(const JsonVal *o, const char *key) {
    long long n = json_int_or(json_get(o, key), 0);
    return n > 0 ? n : 0;
}

int web_sync_progress_update(const JsonVal *params) {
    SyncProgress p;
    memset(&p, 0, sizeof(p));
    if (!params || params->type != JSON_OBJ ||
        !json_str_to(json_get(params, "state"), p.state, sizeof(p.state)))
        return -EINVAL;
    if (p.state[0] && strcmp(p.state, "syncing") != 0 &&
        strcmp(p.state, "done") != 0 && strcmp(p.state, "stopped") != 0)
        return -EINVAL;
    (void)json_str_to(json_get(params, "name"), p.name, sizeof(p.name));
    (void)json_str_to(json_get(params, "file"), p.file, sizeof(p.file));
    (void)json_str_to(json_get(params, "folder"), p.folder, sizeof(p.folder));
    const JsonVal *quiet = json_get(params, "quiet");
    p.quiet = quiet && quiet->type == JSON_BOOL ? quiet->bval != 0
                                                : json_int_or(quiet, 0) != 0;
    p.files = (int)count_of(params, "files");
    p.files_total = (int)count_of(params, "files_total");
    p.bytes = count_of(params, "bytes");
    p.bytes_total = count_of(params, "bytes_total");
    p.file_bytes = count_of(params, "file_bytes");
    p.file_size = count_of(params, "file_size");
    g_progress = p;
    return 0;
}

void web_sync_progress_reset(void) {
    SyncProgress *p = &g_progress;
    if (strcmp(p->state, "syncing") != 0) return;
    snprintf(p->state, sizeof(p->state), "stopped");
    p->quiet = 0;
    p->file[0] = p->folder[0] = 0;
    p->file_bytes = p->file_size = 0;
}

void web_sync_progress_write(JsonWriter *out) {
    const SyncProgress *p = &g_progress;
    json_obj_open(out, "sync_progress");
    json_str(out, "state", p->state);
    json_str(out, "name", p->name);
    json_int(out, "quiet", p->quiet);
    json_int(out, "files", p->files);
    json_int(out, "files_total", p->files_total);
    json_int(out, "bytes", p->bytes);
    json_int(out, "bytes_total", p->bytes_total);
    json_str(out, "file", p->file);
    json_str(out, "folder", p->folder);
    json_int(out, "file_bytes", p->file_bytes);
    json_int(out, "file_size", p->file_size);
    json_obj_close(out);
}
