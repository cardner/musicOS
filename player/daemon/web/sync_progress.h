/* daemon/web/sync_progress.h - progress of the current sync session (RFC-0009). */
#ifndef PLAYER_DAEMON_WEB_SYNC_PROGRESS_H
#define PLAYER_DAEMON_WEB_SYNC_PROGRESS_H

#include "shared/wire/json.h"

/* Takes the parameters of `web.sync_progress`.  Returns 0 or -EINVAL; a bad
 * report leaves the old one untouched. */
int web_sync_progress_update(const JsonVal *params);

/* musicos-webd stopped: a running sync is lost. */
void web_sync_progress_reset(void);

/* Writes `sync_progress` into the open web.get object. */
void web_sync_progress_write(JsonWriter *out);

#endif /* PLAYER_DAEMON_WEB_SYNC_PROGRESS_H */
