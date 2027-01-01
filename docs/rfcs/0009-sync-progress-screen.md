# RFC-0009: Sync Progress on the Device

- **Status**: Draft (implemented on the player side; tried on one NW-ZX300A)
- **Date**: 2026-12-31
- **Scope**: `webd/`, `player/daemon/web/`, `player/daemon/rpc/`, `player/sdk/` (MIT), `player/frontends/lvgl/`

## 1. Context

A sync over Wi-Fi can take an hour, and the player showed nothing of it but "Syncing" on one tile. This adds a full-screen page that opens when an app opens a sync session and says who syncs, how far it is, which file arrives, and how it ended.

## 2. What the app has to do

Nothing. Every session between `POST /api/v1/sync/begin` and `commit` is shown (also the MCP `begin_upload_session` tool). Only the size of the whole sync is unknown to the player, so `begin` takes two optional fields:

```json
{ "root": "sd", "label": "desktop-sync", "total_files": 112, "total_bytes": 3900000000 }
```

They count what the app is going to upload, not what it deletes or moves. Older players ignore them. With `total_bytes` the page shows a percentage of the bytes, with only `total_files` one of the files, and with neither the number of copied files and the progress of the current one.

An app that finds nothing to do should cancel its session: with no changed file, the page closes without a word.

## 3. Inside the player

- `musicos-webd` counts finished uploads and their size per session, and adds the received part of the open uploads. While a session is open it sends `web.sync_progress` to musicosd, at most once a second and only changes. With no session it does nothing.
- `state` is empty, `syncing`, `done` (committed) or `stopped` (cancelled after changes, timed out, storage taken away). `quiet` is set when nothing arrived for 20 seconds.
- musicosd relays it in `web.get` / `web.changed` as `sync_progress` and turns `syncing` into `stopped` when webd goes away. Only the `webd` role may send it.
- File and folder names go only to the device's own UI. The HTTP API does not report them to other clients.

## 4. The page

- Opens by itself, once per session, but not over a question that waits for an answer or the visualizer. Those go first.
- After `done` it follows the library scan, then says that the sync is finished. That page, and the one after `stopped`, stays until the user closes it or another sync copies something; a session that ends with nothing changed brings it back.
- **Hide** closes it for this session; the Sync tile opens it again, and a toast tells the end.
- A thin ring fills with the percentage. A soft light travels around it while data arrives, in ten small steps a second. It rests when the app is quiet and on a dark or locked screen. Without totals the ring holds the number of files.
- It does not keep the screen on or wake it. The lock screen stays on top.
- After a restart of the UI, an end that it did not see coming is not shown.

## 5. Not covered

- Cancelling a sync from the page: the app would have to agree on it.
- Remaining time.
- The web console's folder sync opens the page, but `beginSync` sends no totals, so there is only a file count. Browser sessions have no label of their own, so the page shows the session's internal one, `webui-folder-sync`.
- Single uploads from the web console's Files page open no session and are not shown.
