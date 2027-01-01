//! What the device shows while an app syncs (RFC-0009): follows the current
//! `sync/begin`..`commit` session and tells musicosd about it once a second
//! with `web.sync_progress`.  Works for every sync app; the totals are the
//! app's own and optional.

use std::sync::Arc;
use std::time::{Duration, Instant};

use serde_json::{Value, json};
use tokio::sync::Notify;

use crate::auth::{AuthContext, CredentialKind};
use crate::http::AppState;
use crate::rpc_bridge::RpcBridgeError;
use crate::sync::{SyncError, SyncSessionInfo};
use crate::uploads::UploadProgress;

/// Without any upload or change for this long, the device says that it waits.
pub const QUIET_AFTER: Duration = Duration::from_secs(20);
/// Longest name and folder sent to musicosd, in bytes.
const TEXT_MAX: usize = 120;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Phase {
    Syncing,
    Done,
    Stopped,
}

#[derive(Debug)]
struct Session {
    sync_id: String,
    name: String,
    phase: Phase,
    files: u64,
    files_total: u64,
    /// Of finished files.
    bytes: u64,
    bytes_total: u64,
    last_activity: Instant,
}

#[derive(Default)]
pub struct SyncProgress {
    session: Option<Session>,
    changed: Arc<Notify>,
}

fn cut(text: &str) -> String {
    let mut out = String::new();
    for c in text.chars().filter(|c| !c.is_control()) {
        if out.len() + c.len_utf8() > TEXT_MAX {
            break;
        }
        out.push(c);
    }
    out
}

impl SyncProgress {
    pub fn begin(&mut self, sync_id: &str, name: &str, files: Option<u64>, bytes: Option<u64>) {
        self.session = Some(Session {
            sync_id: sync_id.to_string(),
            name: cut(name),
            phase: Phase::Syncing,
            files: 0,
            files_total: files.unwrap_or(0),
            bytes: 0,
            bytes_total: bytes.unwrap_or(0),
            last_activity: Instant::now(),
        });
        self.changed.notify_one();
    }

    fn syncing(&mut self, sync_id: Option<&str>) -> Option<&mut Session> {
        self.session
            .as_mut()
            .filter(|s| s.phase == Phase::Syncing && Some(s.sync_id.as_str()) == sync_id)
    }

    /// The app did something in this session.
    pub fn touch(&mut self, sync_id: Option<&str>) {
        if let Some(s) = self.syncing(sync_id) {
            s.last_activity = Instant::now();
        }
    }

    pub fn file_done(&mut self, sync_id: Option<&str>, size: u64) {
        if let Some(s) = self.syncing(sync_id) {
            s.files += 1;
            s.bytes = s.bytes.saturating_add(size);
            s.last_activity = Instant::now();
        }
    }

    pub fn finish(&mut self, sync_id: &str) {
        if let Some(s) = self.syncing(Some(sync_id)) {
            s.phase = Phase::Done;
            self.changed.notify_one();
        }
    }

    /// The app ended the session early.  With nothing changed, there is
    /// nothing to tell the user either.
    pub fn cancel(&mut self, sync_id: &str, changed_files: usize) {
        if let Some(s) = self.syncing(Some(sync_id)) {
            s.phase = Phase::Stopped;
            if changed_files == 0 {
                self.session = None;
            }
            self.changed.notify_one();
        }
    }

    /// `active`: the session that is open now.  One that went away without a
    /// commit ran out of time or lost its storage.
    pub fn check(&mut self, active: Option<&str>) {
        if let Some(s) = self.session.as_mut()
            && s.phase == Phase::Syncing
            && active != Some(s.sync_id.as_str())
        {
            s.phase = Phase::Stopped;
        }
    }

    fn sync_id(&self) -> Option<String> {
        self.session
            .as_ref()
            .filter(|s| s.phase == Phase::Syncing)
            .map(|s| s.sync_id.clone())
    }

    /// Parameters of `web.sync_progress`.
    fn doc(&self, upload: &UploadProgress) -> Value {
        let Some(s) = self.session.as_ref() else {
            return json!({ "state": "" });
        };
        let syncing = s.phase == Phase::Syncing;
        let path = if syncing { upload.path.as_str() } else { "" };
        let (folder, file) = path.rsplit_once('/').unwrap_or(("", path));
        // Without the storage: /sd/Artist/Album -> Artist/Album.
        let folder = folder.trim_start_matches('/');
        let folder = folder.split_once('/').map_or("", |(_, rest)| rest);
        json!({
            "state": match s.phase {
                Phase::Syncing => "syncing",
                Phase::Done => "done",
                Phase::Stopped => "stopped",
            },
            "name": s.name,
            "quiet": syncing && s.last_activity.elapsed() >= QUIET_AFTER,
            "files": s.files,
            "files_total": s.files_total,
            "bytes": s.bytes.saturating_add(if syncing { upload.received } else { 0 }),
            "bytes_total": s.bytes_total,
            "file": cut(file),
            "folder": cut(folder),
            "file_bytes": if syncing { upload.offset } else { 0 },
            "file_size": if syncing { upload.size } else { 0 },
        })
    }
}

/* The coordinator's lock is held around every begin and end, and in `current`,
 * so that a normal end is never taken for a lost session. */

pub fn begun(
    state: &AppState,
    info: &SyncSessionInfo,
    ctx: &AuthContext,
    files: Option<u64>,
    bytes: Option<u64>,
) {
    let name = match ctx.kind {
        CredentialKind::Agent if !ctx.label.is_empty() => &ctx.label,
        _ => &info.label,
    };
    let mut p = state.sync_progress.lock().unwrap();
    p.begin(&info.sync_id, name, files, bytes);
}

pub fn commit(state: &AppState, sync_id: &str, owner: &str) -> Result<SyncSessionInfo, SyncError> {
    let mut sync = state.sync.lock().unwrap();
    let info = sync.commit(sync_id, owner)?;
    state.sync_progress.lock().unwrap().finish(sync_id);
    Ok(info)
}

pub fn cancel(state: &AppState, sync_id: &str, owner: &str) -> Result<SyncSessionInfo, SyncError> {
    let mut sync = state.sync.lock().unwrap();
    let info = sync.cancel(sync_id, owner)?;
    let mut p = state.sync_progress.lock().unwrap();
    p.cancel(sync_id, info.mutated_files as usize);
    Ok(info)
}

pub fn current(state: &AppState) -> (Value, bool) {
    let id = {
        let sync = state.sync.lock().unwrap();
        let active = sync.active_info().map(|i| i.sync_id);
        let mut p = state.sync_progress.lock().unwrap();
        p.check(active.as_deref());
        p.sync_id()
    };
    let upload = match &id {
        Some(id) => state.uploads.lock().unwrap().progress(id),
        None => UploadProgress::default(),
    };
    let doc = state.sync_progress.lock().unwrap().doc(&upload);
    (doc, id.is_some())
}

/// Sleeps until a session begins, then reports once a second until its end has
/// reached musicosd.
pub async fn publish_loop(state: Arc<AppState>, mut stop: tokio::sync::watch::Receiver<bool>) {
    let changed = Arc::clone(&state.sync_progress.lock().unwrap().changed);
    let mut sent = json!({ "state": "" });
    let mut link = 0;
    let mut busy = false;
    loop {
        tokio::select! {
            _ = changed.notified() => {}
            _ = tokio::time::sleep(Duration::from_secs(1)), if busy => {}
            _ = stop.wait_for(|&s| s) => return,
        }
        let (doc, syncing) = current(&state);
        let now_link = state.rpc_link.load(std::sync::atomic::Ordering::SeqCst);
        if now_link != 0 && (doc != sent || now_link != link) {
            let told = state
                .rpc_handle()
                .call("web.sync_progress", doc.clone(), false)
                .await;
            if matches!(told, Ok(_) | Err(RpcBridgeError::Rejected(_))) {
                sent = doc.clone();
                link = now_link;
            }
        }
        busy = syncing || doc != sent;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn upload(path: &str, offset: u64, size: u64) -> UploadProgress {
        UploadProgress { path: path.into(), offset, size, received: offset }
    }

    #[test]
    fn counts_files_and_bytes_of_its_own_session() {
        let mut p = SyncProgress::default();
        assert_eq!(p.doc(&UploadProgress::default())["state"], "");
        p.begin("a", "Desktop\u{7} Sync", Some(3), Some(1000));
        p.file_done(Some("a"), 400);
        p.file_done(Some("b"), 9);
        p.file_done(None, 9);
        let d = p.doc(&upload("/sd/Artist/Album/02 Song.flac", 100, 300));
        assert_eq!(d["state"], "syncing");
        assert_eq!(d["name"], "Desktop Sync");
        assert_eq!((&d["files"], &d["files_total"]), (&json!(1), &json!(3)));
        assert_eq!((&d["bytes"], &d["bytes_total"]), (&json!(500), &json!(1000)));
        assert_eq!(d["file"], "02 Song.flac");
        assert_eq!(d["folder"], "Artist/Album");
        assert_eq!(d["quiet"], false);
        // A file in the music folder itself.
        assert_eq!(p.doc(&upload("/sd/x.m3u", 1, 2))["folder"], "");
    }

    #[test]
    fn ends_as_done_stopped_or_not_at_all() {
        let mut p = SyncProgress::default();
        p.begin("a", "App", None, None);
        p.finish("other");
        p.check(Some("a"));
        assert_eq!(p.sync_id().as_deref(), Some("a"));
        p.finish("a");
        p.check(None);
        let d = p.doc(&upload("/sd/x", 5, 9));
        assert_eq!((&d["state"], &d["file"], &d["bytes"]), (&json!("done"), &json!(""), &json!(0)));

        p.begin("b", "App", None, None);
        p.cancel("b", 0);
        assert_eq!(p.doc(&UploadProgress::default())["state"], "");
        p.begin("c", "App", None, None);
        p.cancel("c", 2);
        assert_eq!(p.doc(&UploadProgress::default())["state"], "stopped");
        p.begin("d", "App", None, None);
        p.check(None);
        assert_eq!(p.doc(&UploadProgress::default())["state"], "stopped");
    }

    #[test]
    fn says_when_the_app_is_quiet() {
        let mut p = SyncProgress::default();
        p.begin("a", "App", None, None);
        let Some(old) = Instant::now().checked_sub(QUIET_AFTER) else { return };
        p.session.as_mut().unwrap().last_activity = old;
        assert_eq!(p.doc(&UploadProgress::default())["quiet"], true);
        p.touch(Some("a"));
        assert_eq!(p.doc(&UploadProgress::default())["quiet"], false);
    }

    #[test]
    fn long_names_are_cut_between_characters() {
        let long = "\u{97f3}".repeat(100);
        assert_eq!(cut(&long).len(), 120);
        assert_eq!(cut(&format!("a{long}")).len(), 118);
    }
}
