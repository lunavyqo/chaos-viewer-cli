//! Read sm64ds-style C/C++ language-mode audit output from a local decomp.
//!
//! Authority: `tools/langmode_audit.py` in the decomp (see
//! `notes/plan-cpp-language-mode.md`). Phase 1 work is the **layout-free**
//! set: SDK namespaces with no `this` / vtable / class header.

use std::collections::HashSet;
use std::path::{Path, PathBuf};
use std::process::Command;

use anyhow::{bail, Context, Result};

/// One unmigrated file from `langmode_audit.py --list …`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LangmodeFile {
    /// Path relative to decomp root, e.g. `src/_ZN4cstd6strlenEPKc.c`.
    pub rel_path: String,
    /// Mangled symbol stem (basename without extension).
    pub symbol: String,
}

/// Extract the mangled stem from a `src/…/_Z….c[pp]` path.
pub fn symbol_from_src_path(rel: &str) -> Option<String> {
    let name = Path::new(rel).file_stem()?.to_str()?;
    if name.starts_with("_Z") {
        Some(name.to_string())
    } else {
        None
    }
}

/// Run `python3 tools/langmode_audit.py --list <which>` in `local_repo`.
///
/// `which`: `layout-free` (Phase 1), `c-mangled`, `cpp-handspelled`, `excluded`.
pub fn list_langmode_files(local_repo: &Path, which: &str) -> Result<Vec<LangmodeFile>> {
    let script = local_repo.join("tools").join("langmode_audit.py");
    if !script.is_file() {
        bail!(
            "no tools/langmode_audit.py under {} — Phase 1 list needs a sm64ds-shaped decomp",
            local_repo.display()
        );
    }
    let out = Command::new("python3")
        .arg(&script)
        .args(["--list", which])
        .current_dir(local_repo)
        .output()
        .with_context(|| format!("run python3 {}", script.display()))?;
    if !out.status.success() {
        let stderr = String::from_utf8_lossy(&out.stderr);
        bail!(
            "langmode_audit.py --list {which} failed ({}): {stderr}",
            out.status
        );
    }
    let text = String::from_utf8_lossy(&out.stdout);
    let mut rows = Vec::new();
    for line in text.lines() {
        let rel = line.trim();
        if rel.is_empty() || rel.starts_with('#') {
            continue;
        }
        let symbol = symbol_from_src_path(rel).unwrap_or_else(|| {
            Path::new(rel)
                .file_stem()
                .and_then(|s| s.to_str())
                .unwrap_or(rel)
                .to_string()
        });
        rows.push(LangmodeFile {
            rel_path: rel.to_string(),
            symbol,
        });
    }
    rows.sort_by(|a, b| a.rel_path.cmp(&b.rel_path));
    Ok(rows)
}

/// Phase 1 work list: layout-free SDK namespace files (zero layout risk).
pub fn list_phase1_layout_free(local_repo: &Path) -> Result<Vec<LangmodeFile>> {
    list_langmode_files(local_repo, "layout-free")
}

/// Set of mangled symbols in the Phase 1 list (for atlas filtering).
pub fn phase1_symbol_set(local_repo: &Path) -> Result<HashSet<String>> {
    Ok(list_phase1_layout_free(local_repo)?
        .into_iter()
        .map(|r| r.symbol)
        .collect())
}

/// Read source text for a candidate under `local_repo`.
pub fn read_src(local_repo: &Path, rel_path: &str) -> Option<String> {
    let p = local_repo.join(rel_path);
    std::fs::read_to_string(p)
        .ok()
        .map(|s| s.trim_end().to_string())
}

/// Absolute path helper for status lines.
pub fn abs_src(local_repo: &Path, rel_path: &str) -> PathBuf {
    local_repo.join(rel_path)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn symbol_from_mangled_path() {
        assert_eq!(
            symbol_from_src_path("src/_ZN4cstd6strlenEPKc.c").as_deref(),
            Some("_ZN4cstd6strlenEPKc")
        );
        assert_eq!(
            symbol_from_src_path("src/engine/fader/_ZN5Fader13AdvanceInterpEv.cpp").as_deref(),
            Some("_ZN5Fader13AdvanceInterpEv")
        );
        assert_eq!(symbol_from_src_path("src/func_02000000.c"), None);
    }
}
