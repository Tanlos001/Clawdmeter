//! Fork feature: the board's Homelab page.
//!
//! A script on this computer (`tools/homelab/Clawdmeter-Homelab.ps1`,
//! `docs/homelab.md`) writes one small JSON object to `homelab.json` in the
//! state dir: services up or down, a few stats, what's playing on Jellyfin and
//! the newest ntfy alert. The app forwards it to the board as its own write,
//! never mixed into the usage payload. The board tells it apart by the `hx`
//! key (`firmware/src/homelab.h`).
//!
//! [`HomelabFeed`] decides when: it looks at the file every
//! [`CHECK_SECS`], sends it when its content changes, and again every
//! [`RESEND_SECS`] so the board knows it is still current (it marks the page
//! stale after three minutes without a write). A new link resends at once.
//! I/O-light and clock-injected, so it is tested without a board.

use std::path::{Path, PathBuf};

/// How often the file is read.
pub const CHECK_SECS: i64 = 5;
/// The same content again after this long, so the board's page stays fresh.
pub const RESEND_SECS: i64 = 60;

/// Read the file and turn it into one compact write, or `None` with the
/// reason: missing, not JSON, not an object with `hx`, or over `max` bytes
/// once compacted (the board's receive buffer).
pub fn read_payload(path: &Path, max: usize) -> Result<Vec<u8>, String> {
    let raw = std::fs::read(path).map_err(|e| format!("{}: {e}", path.display()))?;
    encode(&raw, max)
}

/// [`read_payload`] without the file: `raw` is the file's bytes.
pub fn encode(raw: &[u8], max: usize) -> Result<Vec<u8>, String> {
    // PowerShell's Out-File and Set-Content can add a UTF-8 BOM.
    let raw = raw.strip_prefix(&[0xEF, 0xBB, 0xBF]).unwrap_or(raw);
    let v: serde_json::Value = serde_json::from_slice(raw).map_err(|e| format!("not JSON: {e}"))?;
    let obj = v.as_object().ok_or("not a JSON object")?;
    if !obj.contains_key("hx") {
        return Err("no \"hx\" key".into());
    }
    let bytes = serde_json::to_vec(&v).map_err(|e| e.to_string())?;
    if bytes.len() > max {
        return Err(format!("{} bytes, over the board's {max}", bytes.len()));
    }
    Ok(bytes)
}

/// When to send the homelab file.
#[derive(Debug)]
pub struct HomelabFeed {
    path: PathBuf,
    max: usize,
    checked_at: Option<i64>,
    sent: Option<Vec<u8>>,
    sent_at: i64,
    last_error: Option<String>,
}

impl HomelabFeed {
    /// A feed for the file at `path`, writes capped at `max` bytes.
    pub fn new(path: PathBuf, max: usize) -> Self {
        HomelabFeed { path, max, checked_at: None, sent: None, sent_at: 0, last_error: None }
    }

    /// The file this feed reads.
    pub fn path(&self) -> &Path {
        &self.path
    }

    /// The link went away: the next one gets the file at once.
    pub fn forget_link(&mut self) {
        self.sent = None;
        self.checked_at = None;
    }

    /// The bytes to write now, if any. Call every tick; reads the file at
    /// most every [`CHECK_SECS`]. A file that can't be used is logged once
    /// per distinct reason and otherwise ignored (the board keeps its page).
    pub fn next(&mut self, now: i64) -> Option<Vec<u8>> {
        if self.checked_at.is_some_and(|t| now - t < CHECK_SECS) {
            return None;
        }
        self.checked_at = Some(now);
        match read_payload(&self.path, self.max) {
            Ok(bytes) => {
                self.last_error = None;
                let changed = self.sent.as_deref() != Some(bytes.as_slice());
                (changed || now - self.sent_at >= RESEND_SECS).then_some(bytes)
            }
            Err(e) => {
                // A missing file is the normal state without the script.
                if self.path.exists() && self.last_error.as_deref() != Some(e.as_str()) {
                    log::warn!("homelab: {e}");
                }
                self.last_error = Some(e);
                None
            }
        }
    }

    /// `bytes` reached the board.
    pub fn mark_sent(&mut self, now: i64, bytes: Vec<u8>) {
        self.sent = Some(bytes);
        self.sent_at = now;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn compacts_and_checks_the_object() {
        let out = encode(b"\xEF\xBB\xBF{ \"hx\": 1, \"sv\": [[\"Jellyfin\", 1]] }\r\n", 500).unwrap();
        assert_eq!(out, br#"{"hx":1,"sv":[["Jellyfin",1]]}"#);
        assert!(encode(b"[1,2]", 500).is_err());
        assert!(encode(br#"{"s":45}"#, 500).is_err());
        assert!(encode(b"{nope", 500).is_err());
        let big = format!(r#"{{"hx":1,"x":"{}"}}"#, "a".repeat(600));
        assert!(encode(big.as_bytes(), 500).unwrap_err().contains("over"));
    }

    #[test]
    fn sends_on_change_and_on_the_resend_interval() {
        let dir = std::env::temp_dir().join(format!("clawdmeter-homelab-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let path = dir.join("homelab.json");
        let mut feed = HomelabFeed::new(path.clone(), 500);

        assert_eq!(feed.next(0), None, "no file yet");
        std::fs::write(&path, br#"{"hx":1}"#).unwrap();
        assert_eq!(feed.next(1), None, "checked less than CHECK_SECS ago");
        let first = feed.next(CHECK_SECS).expect("first content goes out");
        feed.mark_sent(CHECK_SECS, first);
        assert_eq!(feed.next(2 * CHECK_SECS), None, "same content, too soon");

        std::fs::write(&path, br#"{"hx":1,"sv":[["NPM",0]]}"#).unwrap();
        let changed = feed.next(3 * CHECK_SECS).expect("a change goes out at once");
        feed.mark_sent(3 * CHECK_SECS, changed);

        let later = 3 * CHECK_SECS + RESEND_SECS;
        assert!(feed.next(later).is_some(), "resent to keep the page fresh");

        feed.forget_link();
        assert!(feed.next(later + 1).is_some(), "a new link gets it at once");
        std::fs::remove_dir_all(&dir).ok();
    }
}
