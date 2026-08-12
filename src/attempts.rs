//! Local match-attempt log (`config/match_attempts.jsonl`) → try-tree for the TUI.

use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};

use serde::Deserialize;

/// One attempt log row (fields used for detail display).
#[derive(Debug, Clone, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AttemptRecord {
    #[serde(default)]
    pub schema_version: Option<u32>,
    #[serde(default)]
    pub function_id: Option<String>,
    #[serde(default)]
    pub attempt_id: Option<String>,
    #[serde(default)]
    pub parent_attempt_id: Option<String>,
    #[serde(default)]
    pub module: Option<String>,
    #[serde(default)]
    pub name: Option<String>,
    #[serde(default)]
    pub status: Option<String>,
    #[serde(default)]
    pub kind: Option<String>,
    #[serde(default)]
    pub model: Option<String>,
    #[serde(default)]
    pub reasoning: Option<String>,
    #[serde(default)]
    pub harness: Option<String>,
    #[serde(default)]
    pub author: Option<String>,
    #[serde(default)]
    pub divergences: Option<u64>,
    #[serde(default)]
    pub prev_best_divergences: Option<u64>,
    #[serde(default)]
    pub improved_near_miss: Option<bool>,
    #[serde(default)]
    pub note: Option<String>,
    #[serde(default)]
    pub used_near_miss_draft: Option<bool>,
    #[serde(default)]
    pub used_ghidra_draft: Option<bool>,
}

impl AttemptRecord {
    pub fn function_id(&self) -> Option<&str> {
        self.function_id
            .as_deref()
            .map(str::trim)
            .filter(|s| !s.is_empty())
    }

    pub fn attempt_id(&self) -> Option<&str> {
        self.attempt_id
            .as_deref()
            .map(str::trim)
            .filter(|s| !s.is_empty())
    }

    fn short_id(id: &str) -> String {
        let t = id.trim();
        if t.len() <= 10 {
            t.to_string()
        } else {
            format!("{}…", &t[..8])
        }
    }

    fn summary_line(&self) -> String {
        let status = self.status.as_deref().unwrap_or("?");
        let mut bits = vec![status.to_string()];
        if let Some(d) = self.divergences {
            bits.push(format!("div={d}"));
        }
        if self.improved_near_miss == Some(true) {
            bits.push("improved".into());
        }
        if let Some(k) = self.kind.as_deref().filter(|s| !s.is_empty()) {
            bits.push(k.to_string());
        }
        if let Some(m) = self.model.as_deref().filter(|s| !s.is_empty()) {
            bits.push(m.to_string());
        }
        if let Some(h) = self.harness.as_deref().filter(|s| !s.is_empty()) {
            bits.push(h.to_string());
        }
        if let Some(a) = self.author.as_deref().filter(|s| !s.is_empty()) {
            bits.push(format!("by={a}"));
        }
        let mut draft = Vec::new();
        if self.used_near_miss_draft == Some(true) {
            draft.push("nm");
        }
        if self.used_ghidra_draft == Some(true) {
            draft.push("gh");
        }
        if !draft.is_empty() {
            bits.push(format!("drafts={}", draft.join("+")));
        }
        bits.join(" · ")
    }
}

/// In-memory index of attempts by functionId.
#[derive(Debug, Clone, Default)]
pub struct AttemptLog {
    by_function: HashMap<String, Vec<AttemptRecord>>,
    /// Source path when loaded (for status display).
    pub path: Option<PathBuf>,
}

impl AttemptLog {
    pub fn is_empty(&self) -> bool {
        self.by_function.is_empty()
    }

    pub fn function_count(&self) -> usize {
        self.by_function.len()
    }

    pub fn attempts_for(&self, function_id: &str) -> &[AttemptRecord] {
        self.by_function
            .get(function_id)
            .map(|v| v.as_slice())
            .unwrap_or(&[])
    }

    /// Load from `local_repo/config/match_attempts.jsonl` when present.
    pub fn load_from_local_repo(local_repo: Option<&Path>) -> Self {
        let Some(repo) = local_repo else {
            return Self::default();
        };
        let path = repo.join("config").join("match_attempts.jsonl");
        Self::load_path(&path)
    }

    pub fn load_path(path: &Path) -> Self {
        let Ok(text) = fs::read_to_string(path) else {
            return Self::default();
        };
        let mut by_function: HashMap<String, Vec<AttemptRecord>> = HashMap::new();
        for line in text.lines() {
            let line = line.trim();
            if line.is_empty() {
                continue;
            }
            let Ok(rec) = serde_json::from_str::<AttemptRecord>(line) else {
                continue;
            };
            let Some(fid) = rec.function_id().map(str::to_string) else {
                continue;
            };
            by_function.entry(fid).or_default().push(rec);
        }
        Self {
            by_function,
            path: Some(path.to_path_buf()),
        }
    }

    /// Render a compact attempt tree for the detail pane (empty if none).
    pub fn format_tree_lines(&self, function_id: &str, max_nodes: usize) -> Vec<String> {
        let records = self.attempts_for(function_id);
        if records.is_empty() {
            return Vec::new();
        }

        // Index by attemptId; keep first occurrence order as append order.
        let mut by_id: HashMap<String, usize> = HashMap::new();
        for (i, r) in records.iter().enumerate() {
            if let Some(id) = r.attempt_id() {
                by_id.entry(id.to_string()).or_insert(i);
            }
        }

        // Children lists (parent id -> indices into records).
        let mut children: HashMap<String, Vec<usize>> = HashMap::new();
        let mut roots: Vec<usize> = Vec::new();
        for (i, r) in records.iter().enumerate() {
            match r
                .parent_attempt_id
                .as_deref()
                .map(str::trim)
                .filter(|s| !s.is_empty())
            {
                Some(p) if by_id.contains_key(p) => {
                    children.entry(p.to_string()).or_default().push(i);
                }
                _ => roots.push(i),
            }
        }

        let mut out = Vec::new();
        out.push(format!(
            "attempt tree ({} tries · local match_attempts.jsonl):",
            records.len()
        ));

        let mut shown = 0usize;
        let mut pending: Vec<(usize, usize)> = Vec::new();
        // depth-first preorder; children pushed rev so first child pops first
        for r in roots.into_iter().rev() {
            pending.push((r, 0));
        }
        while let Some((idx, depth)) = pending.pop() {
            if shown >= max_nodes {
                out.push(format!(
                    "  … +{} more tries (open config/match_attempts.jsonl)",
                    records.len().saturating_sub(shown)
                ));
                break;
            }
            let r = &records[idx];
            let aid = r.attempt_id().unwrap_or("?");
            let indent = "  ".repeat(depth.saturating_add(1));
            let branch = if depth == 0 { "●" } else { "└" };
            out.push(format!(
                "{indent}{branch} {}  {}",
                AttemptRecord::short_id(aid),
                r.summary_line()
            ));
            if let Some(note) = r.note.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
                let n = if note.len() > 72 {
                    format!("{}…", &note[..70])
                } else {
                    note.to_string()
                };
                out.push(format!("{indent}    note: {n}"));
            }
            shown += 1;
            if let Some(id) = r.attempt_id() {
                if let Some(kids) = children.get(id) {
                    for &k in kids.iter().rev() {
                        pending.push((k, depth + 1));
                    }
                }
            }
        }
        out
    }
}

/// Whether a claims lock handle is "mine" for the signed-in session.
///
/// Matches:
/// - exact handle (`lunavyqo`)
/// - slash agent suffix (`lunavyqo/claude`, `lunavyqo/grok`)
/// - parenthetical decoration (`lunavyqo (Grok)`, `lunavyqo (Claude-assisted)`)
///
/// Agents often write CLAIMS.md Who as `github (Grok)` instead of the GitHub
/// login. Those are still the operator's locks.
pub fn lock_is_mine(lock_handle: &str, my_handle: Option<&str>) -> bool {
    let Some(me) = my_handle.map(str::trim).filter(|s| !s.is_empty()) else {
        return false;
    };
    let lock = lock_handle.trim();
    if lock.is_empty() {
        return false;
    }
    if lock.eq_ignore_ascii_case(me) {
        return true;
    }
    let lock_lc = lock.to_ascii_lowercase();
    let me_lc = me.to_ascii_lowercase();
    if lock_lc.starts_with(&format!("{me_lc}/")) || lock_lc.starts_with(&format!("{me_lc} (")) {
        return true;
    }
    // First token before space / slash / open-paren.
    let first = lock_lc.split([' ', '/', '(', '[']).next().unwrap_or("");
    first == me_lc
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lock_is_mine_exact_and_prefix() {
        assert!(lock_is_mine("lunavyqo", Some("lunavyqo")));
        assert!(lock_is_mine("lunavyqo/claude", Some("lunavyqo")));
        assert!(lock_is_mine("lunavyqo (Grok)", Some("lunavyqo")));
        assert!(lock_is_mine("lunavyqo (Claude-assisted)", Some("lunavyqo")));
        assert!(lock_is_mine("LUNAVYQO (Grok)", Some("lunavyqo")));
        assert!(!lock_is_mine("andrewboudreau", Some("lunavyqo")));
        assert!(!lock_is_mine("lunavyqo", None));
        assert!(!lock_is_mine("notlunavyqo", Some("lunavyqo")));
        assert!(!lock_is_mine("lunavyqo-imposter", Some("lunavyqo")));
    }

    #[test]
    fn format_tree_roots_and_child() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("match_attempts.jsonl");
        let lines = [
            r#"{"schemaVersion":1,"functionId":"arm9:0x200","attemptId":"aaaaaaaa","parentAttemptId":null,"status":"near_miss","divergences":10,"kind":"ai","model":"grok","harness":"grok-build"}"#,
            r#"{"schemaVersion":1,"functionId":"arm9:0x200","attemptId":"bbbbbbbb","parentAttemptId":"aaaaaaaa","status":"matched","divergences":0,"kind":"ai","model":"grok","harness":"grok-build","improvedNearMiss":true}"#,
            r#"{"schemaVersion":1,"functionId":"arm9:0x999","attemptId":"cccccccc","parentAttemptId":null,"status":"no_progress"}"#,
        ];
        fs::write(&path, lines.join("\n")).unwrap();
        let log = AttemptLog::load_path(&path);
        assert_eq!(log.function_count(), 2);
        let tree = log.format_tree_lines("arm9:0x200", 20);
        assert!(tree[0].contains("2 tries"));
        let joined = tree.join("\n");
        assert!(joined.contains("near_miss"));
        assert!(joined.contains("matched"));
        assert!(joined.contains("aaaaaaaa") || joined.contains("aaaaaaa…"));
    }
}
