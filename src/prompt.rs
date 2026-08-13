//! Prompt builder for AI matching tasks.
//!
//! Text layout is kept in lock-step with
//! `tangosdev/chaos-viewer` `src/App.tsx` (`promptHeader` / `promptSection` /
//! `promptFooter`), joined as `parts.join("\n\n")`.

use std::path::{Path, PathBuf};

use crate::claims::ClaimsSession;
use crate::schema::{ChaosFunction, FunctionDetail, ProjectConfig};

const BATCH_MAX: usize = 16;
const MAX_DISASM_LINES: usize = 90;

/// Resolved near-miss tip C (from details or local `nearmiss/db.jsonl`).
#[derive(Debug, Clone)]
pub struct NearMissDraft {
    pub text: String,
    pub draft_div: Option<u64>,
    /// `details` | `nearmiss_db` | `src_path`
    pub source: &'static str,
}

#[derive(Debug, Clone)]
pub struct PromptOptions {
    pub claims_session: Option<ClaimsSession>,
    /// When true, attach a stored near-miss / NONMATCHING C draft from details
    /// and/or local `nearmiss/db.jsonl` (not Ghidra). Default **true**.
    pub include_near_miss_draft: bool,
    /// When true, attach decompiler C (Hex-Rays `hexrays_out/` and/or Ghidra
    /// `ghidra_out/` / GHIDRA SCAFFOLD) and allow live IDA/Hex-Rays MCP.
    /// Default **true** — no-op when nothing is found.
    pub include_ghidra_draft: bool,
    /// Directory of `0xXXXXXXXX.c` Ghidra dumps (default: `ghidra_out` under
    /// `local_repo` / cwd when building from the TUI).
    pub ghidra_dir: Option<PathBuf>,
    /// Directory of `0xXXXXXXXX.c` Hex-Rays dumps (default: `hexrays_out`).
    pub hexrays_dir: Option<PathBuf>,
    /// Decomp checkout root (`local_repo`). Used to read `nearmiss/db.jsonl`
    /// tip C when details are missing or stale.
    pub local_repo: Option<PathBuf>,
    /// Prefill `matchProvenance.model` in experimental MATCH_RESULT (slug).
    /// Empty / None → example default `grok-4.5`.
    pub provenance_model: Option<String>,
    /// Prefill `matchProvenance.reasoning` (`high` | `medium` | `low` | `none`).
    pub provenance_reasoning: Option<String>,
    /// Prefill `matchProvenance.harness` (slug, e.g. `grok-build`).
    pub provenance_harness: Option<String>,
    /// Free text appended at the end of the rendered prompt (after footer).
    ///
    /// One-off operator notes without a new template. TUI: Prompt **`a`**
    /// (session RAM only). CLI: `chaos prompt --append` (that process only).
    pub quick_addition: Option<String>,
    /// Phase emphasis for the `chaos-cpp-migrate` built-in template.
    pub cpp_migrate_phase: Option<crate::cpp_migrate::CppMigratePhase>,
}

impl Default for PromptOptions {
    fn default() -> Self {
        Self {
            claims_session: None,
            include_near_miss_draft: true,
            include_ghidra_draft: true,
            ghidra_dir: None,
            hexrays_dir: None,
            local_repo: None,
            provenance_model: None,
            provenance_reasoning: None,
            provenance_harness: None,
            quick_addition: None,
            cpp_migrate_phase: None,
        }
    }
}

/// Append optional quick-addition text after a fully rendered prompt body.
pub fn append_quick_addition(body: String, opts: &PromptOptions) -> String {
    let Some(add) = opts
        .quick_addition
        .as_ref()
        .map(|s| s.trim())
        .filter(|s| !s.is_empty())
    else {
        return body;
    };
    let mut out = body;
    if !out.ends_with('\n') {
        out.push('\n');
    }
    out.push('\n');
    out.push_str("======================================================================\n");
    out.push_str("QUICK ADDITION\n");
    out.push_str("======================================================================\n");
    out.push_str(add);
    if !add.ends_with('\n') {
        out.push('\n');
    }
    out
}

/// True if text looks like a Ghidra / decompiler scaffold (not a human near-miss).
pub fn is_ghidra_scaffold_text(s: &str) -> bool {
    let head = s.chars().take(400).collect::<String>();
    head.contains("GHIDRA SCAFFOLD")
        || head.contains("Ghidra") && head.contains("decompiler")
        || head.contains("/* The decompiler")
}

/// True if text looks like a Hex-Rays / IDA dump (not a human near-miss).
pub fn is_hexrays_scaffold_text(s: &str) -> bool {
    let head = s.chars().take(400).collect::<String>();
    head.contains("HEXRAYS SCAFFOLD")
        || head.contains("HEX-RAYS SCAFFOLD")
        || head.contains("Hex-Rays")
        || head.contains("hexrays")
}

/// Load `ghidra_out/0x{addr:08x}.c` (and a few name variants).
pub fn load_ghidra_draft_file(dir: &Path, addr: u64) -> Option<String> {
    load_decomp_dump_file(dir, addr)
}

/// Load a dumped decompiler C file (`0xADDR.c` name variants).
pub fn load_decomp_dump_file(dir: &Path, addr: u64) -> Option<String> {
    if !dir.is_dir() {
        return None;
    }
    let candidates = [
        dir.join(format!("0x{addr:08x}.c")),
        dir.join(format!("0x{addr:x}.c")),
        dir.join(format!("{addr:08x}.c")),
    ];
    for p in candidates {
        if let Ok(text) = std::fs::read_to_string(&p) {
            let t = text.trim();
            if !t.is_empty() {
                return Some(t.to_string());
            }
        }
    }
    None
}

/// Resolve Ghidra C for a function: local file first, then detail.draft if tagged.
pub fn resolve_ghidra_draft(
    fn_: &ChaosFunction,
    det: Option<&FunctionDetail>,
    opts: &PromptOptions,
) -> Option<String> {
    if !opts.include_ghidra_draft {
        return None;
    }
    if let Some(dir) = opts.ghidra_dir.as_ref() {
        if let Some(text) = load_decomp_dump_file(dir, fn_.addr) {
            return Some(text);
        }
    }
    if let Some(draft) = det.and_then(|d| d.draft.as_ref()) {
        if is_ghidra_scaffold_text(draft) {
            return Some(draft.trim().to_string());
        }
    }
    None
}

/// Resolve Hex-Rays dump C (`hexrays_out/0x….c`). Preferred over Ghidra when both exist.
pub fn resolve_hexrays_draft(fn_: &ChaosFunction, opts: &PromptOptions) -> Option<String> {
    if !opts.include_ghidra_draft {
        return None;
    }
    let dir = opts.hexrays_dir.as_ref()?;
    load_decomp_dump_file(dir, fn_.addr)
}

/// Overlay index from atlas module names (`ov001`, `ov29`, `overlay9_3`, `ovl12`).
pub fn overlay_index(module: &str) -> Option<u32> {
    let m = module.trim().to_ascii_lowercase();
    let rest = m
        .strip_prefix("overlay9_")
        .or_else(|| m.strip_prefix("overlay_"))
        .or_else(|| m.strip_prefix("ovl"))
        .or_else(|| m.strip_prefix("ov"))?;
    rest.trim_start_matches('_').parse().ok()
}

/// Relative `extracted/` candidates for `idb_open` (first existing file wins).
/// Overlay ELFs (written by [`ensure_overlay_elf`]) come first: `idb_open` has
/// no image-base/processor args, so a raw `.bin` loads at 0x0 as the wrong ISA
/// and Hex-Rays cannot decompile it.
pub fn ida_bin_candidates(module: &str) -> Vec<String> {
    let m = module.trim();
    if m.eq_ignore_ascii_case("arm9") {
        return vec![
            "extracted/arm9_dec.bin".into(),
            "extracted/arm9.bin".into(),
            "extracted/dsd/arm9/arm9.bin".into(),
        ];
    }
    if m.eq_ignore_ascii_case("arm7") {
        return vec!["extracted/arm7.bin".into()];
    }
    if let Some(n) = overlay_index(m) {
        return vec![
            format!("extracted/ida/{m}.elf"),
            format!("extracted/ida/ov{n:03}.elf"),
            format!("extracted/dsd/arm9_overlays/ov{n:03}.elf"),
            format!("extracted/dsd/arm9_overlays/ov{n:03}.bin"),
            format!("extracted/dsd/arm9_overlays/ov{n}.bin"),
            format!("extracted/overlays/overlay_{n:04}.bin"),
            format!("extracted/overlay9_{n:03}.bin"),
            format!("extracted/overlay9_{n}.bin"),
            format!("extracted/ov{n:03}.bin"),
            format!("extracted/{m}.bin"),
        ];
    }
    vec![
        format!("extracted/{m}.bin"),
        format!("extracted/{m}_dec.bin"),
    ]
}

/// ROM load address for `module`, when it can be read from the checkout.
/// arm9 is `0x02004000`. Overlays come from `extracted/dsd/arm9_overlays/overlays.yaml`.
pub fn module_image_base(repo: &Path, module: &str) -> Option<u32> {
    let m = module.trim();
    if m.eq_ignore_ascii_case("arm9") {
        return Some(0x0200_4000);
    }
    if m.eq_ignore_ascii_case("arm7") {
        return Some(0x0238_0000);
    }
    let n = overlay_index(m)?;
    overlay_base_from_yaml(repo, n)
}

fn overlay_base_from_yaml(repo: &Path, id: u32) -> Option<u32> {
    const RELS: &[&str] = &[
        "extracted/dsd/arm9_overlays/overlays.yaml",
        "extracted/dsd/overlays.yaml",
    ];
    for rel in RELS {
        let p = repo.join(rel);
        if let Ok(text) = std::fs::read_to_string(&p) {
            if let Some(b) = parse_overlay_base(&text, id) {
                return Some(b);
            }
        }
    }
    None
}

/// Scan dsd `overlays.yaml` for `id: N` / `base_address: <decimal>`.
pub fn parse_overlay_base(yaml: &str, want: u32) -> Option<u32> {
    let mut cur_id: Option<u32> = None;
    for line in yaml.lines() {
        let t = line.trim().trim_start_matches('-').trim();
        if let Some(rest) = t.strip_prefix("id:") {
            cur_id = rest.trim().parse().ok();
        } else if let Some(rest) = t.strip_prefix("base_address:") {
            if cur_id == Some(want) {
                return rest.trim().parse().ok();
            }
        }
    }
    None
}

fn overlay_raw_bin(repo: &Path, n: u32, module: &str) -> Option<PathBuf> {
    let cands = [
        format!("extracted/dsd/arm9_overlays/ov{n:03}.bin"),
        format!("extracted/dsd/arm9_overlays/ov{n}.bin"),
        format!("extracted/overlays/overlay_{n:04}.bin"),
        format!("extracted/overlay9_{n:03}.bin"),
        format!("extracted/overlay9_{n}.bin"),
        format!("extracted/ov{n:03}.bin"),
        format!("extracted/{module}.bin"),
    ];
    for rel in cands {
        let p = repo.join(&rel);
        if p.is_file() {
            return Some(p);
        }
    }
    None
}

/// Minimal ELF32 ARM LE ET_EXEC so IDA's ELF loader picks ARM + `base`.
pub fn write_arm_le_elf(payload: &[u8], base: u32, dest: &Path) -> std::io::Result<()> {
    const HDR: usize = 52;
    const PH: usize = 32;
    const ALIGN: usize = 0x1000;
    let mut buf = vec![0u8; ALIGN + payload.len()];
    buf[0..4].copy_from_slice(b"\x7fELF");
    buf[4] = 1;
    buf[5] = 1;
    buf[6] = 1;
    buf[16..18].copy_from_slice(&2u16.to_le_bytes());
    buf[18..20].copy_from_slice(&40u16.to_le_bytes());
    buf[20..24].copy_from_slice(&1u32.to_le_bytes());
    buf[24..28].copy_from_slice(&base.to_le_bytes());
    buf[28..32].copy_from_slice(&(HDR as u32).to_le_bytes());
    buf[36..40].copy_from_slice(&0x0500_0000u32.to_le_bytes());
    buf[40..42].copy_from_slice(&(HDR as u16).to_le_bytes());
    buf[42..44].copy_from_slice(&(PH as u16).to_le_bytes());
    buf[44..46].copy_from_slice(&1u16.to_le_bytes());
    buf[46..48].copy_from_slice(&40u16.to_le_bytes());
    let o = HDR;
    buf[o..o + 4].copy_from_slice(&1u32.to_le_bytes());
    buf[o + 4..o + 8].copy_from_slice(&(ALIGN as u32).to_le_bytes());
    buf[o + 8..o + 12].copy_from_slice(&base.to_le_bytes());
    buf[o + 12..o + 16].copy_from_slice(&base.to_le_bytes());
    let sz = payload.len() as u32;
    buf[o + 16..o + 20].copy_from_slice(&sz.to_le_bytes());
    buf[o + 20..o + 24].copy_from_slice(&sz.to_le_bytes());
    buf[o + 24..o + 28].copy_from_slice(&5u32.to_le_bytes());
    buf[o + 28..o + 32].copy_from_slice(&(ALIGN as u32).to_le_bytes());
    buf[ALIGN..].copy_from_slice(payload);
    if let Some(parent) = dest.parent() {
        std::fs::create_dir_all(parent)?;
    }
    std::fs::write(dest, &buf)
}

/// Write `extracted/ida/<module>.elf` at the overlay ROM load address if missing/stale.
pub fn ensure_overlay_elf(repo: &Path, module: &str, n: u32, base: u32) -> Option<PathBuf> {
    let src = overlay_raw_bin(repo, n, module)?;
    let dest = repo.join(format!("extracted/ida/{module}.elf"));
    let stale = match (std::fs::metadata(&dest), std::fs::metadata(&src)) {
        (Ok(d), Ok(s)) => d.modified().ok() < s.modified().ok(),
        (Err(_), _) => true,
        _ => false,
    };
    if stale {
        let payload = std::fs::read(&src).ok()?;
        write_arm_le_elf(&payload, base, &dest).ok()?;
    }
    if dest.is_file() {
        Some(dest.canonicalize().unwrap_or(dest))
    } else {
        None
    }
}

/// First existing candidate under `repo`, if any.
/// Overlays: write/reuse an ARM ELF wrapper so `idb_open` gets the ROM VA.
pub fn resolve_ida_bin(repo: &Path, module: &str) -> Option<PathBuf> {
    if let Some(n) = overlay_index(module) {
        if let Some(base) = module_image_base(repo, module) {
            if let Some(p) = ensure_overlay_elf(repo, module, n, base) {
                return Some(p);
            }
        }
    }
    for rel in ida_bin_candidates(module) {
        let p = repo.join(&rel);
        if p.is_file() {
            return Some(p.canonicalize().unwrap_or(p));
        }
    }
    None
}

/// Load tip C from sm64ds-shaped `nearmiss/db.jsonl` under a decomp root.
///
/// Record keys: `module`, `addr` (hex string), `c_source`, `divergences`.
pub fn load_nearmiss_db_tip(repo: &Path, module: &str, addr: u64) -> Option<NearMissDraft> {
    let path = repo.join("nearmiss").join("db.jsonl");
    let text = std::fs::read_to_string(path).ok()?;
    let want_addr = format!("0x{addr:08x}");
    let want_addr_short = format!("0x{addr:x}");
    for line in text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let v: serde_json::Value = match serde_json::from_str(line) {
            Ok(v) => v,
            Err(_) => continue,
        };
        let m = v.get("module").and_then(|x| x.as_str()).unwrap_or("");
        if m != module {
            continue;
        }
        let a = v.get("addr").and_then(|x| x.as_str()).unwrap_or("");
        let addr_ok = a.eq_ignore_ascii_case(&want_addr)
            || a.eq_ignore_ascii_case(&want_addr_short)
            || a.parse::<u64>()
                .ok()
                .or_else(|| u64::from_str_radix(a.trim_start_matches("0x"), 16).ok())
                == Some(addr);
        if !addr_ok {
            continue;
        }
        let c = v
            .get("c_source")
            .and_then(|x| x.as_str())
            .map(str::trim)
            .filter(|s| !s.is_empty())?;
        let draft_div = v.get("divergences").and_then(|x| x.as_u64()).or_else(|| {
            v.get("divergences")
                .and_then(|x| x.as_i64())
                .map(|i| i as u64)
        });
        return Some(NearMissDraft {
            text: c.to_string(),
            draft_div,
            source: "nearmiss_db",
        });
    }
    None
}

/// Near-miss / NONMATCHING C: details draft first, then local `nearmiss/db.jsonl`.
pub fn resolve_near_miss_draft(
    fn_: &ChaosFunction,
    det: Option<&FunctionDetail>,
    opts: &PromptOptions,
) -> Option<NearMissDraft> {
    if !opts.include_near_miss_draft {
        return None;
    }
    if let Some(draft) = det.and_then(|d| d.draft.as_ref()) {
        if !is_ghidra_scaffold_text(draft) {
            let t = draft.trim();
            if !t.is_empty() {
                return Some(NearMissDraft {
                    text: t.to_string(),
                    draft_div: det.and_then(|d| d.draft_div).or(fn_.div),
                    source: "details",
                });
            }
        }
    }
    if let Some(repo) = opts.local_repo.as_ref() {
        if let Some(mut tip) = load_nearmiss_db_tip(repo, &fn_.module, fn_.addr) {
            if tip.draft_div.is_none() {
                tip.draft_div = fn_.div;
            }
            return Some(tip);
        }
    }
    None
}

pub fn batch_max() -> usize {
    BATCH_MAX
}

/// Build the stock match prompt (match task + attempt tree + provenance).
///
/// Prefer [`crate::templates::TemplateStore::render`] when a user template id
/// is selected. This is the built-in `chaos-viewer` / `chaos-experimental` body
/// (experimental was merged into default).
pub fn build_prompt(
    project: &ProjectConfig,
    functions: &[(ChaosFunction, Option<FunctionDetail>)],
    opts: &PromptOptions,
) -> String {
    build_builtin_prompt(project, functions, opts)
}

/// Stock built-in prompt: retail match task **plus** MATCH_RESULT / attempt tree /
/// matchProvenance (formerly `chaos-experimental` only).
pub fn build_builtin_prompt(
    project: &ProjectConfig,
    functions: &[(ChaosFunction, Option<FunctionDetail>)],
    opts: &PromptOptions,
) -> String {
    // Prefer local tools/chaosviewer.config.json over a stale atlas project block
    // (compiler pin, verify --version, setup, claims, …).
    let project = ProjectConfig::resolve_for_prompt(project, opts.local_repo.as_deref());
    let project = &project;
    let n = if functions.is_empty() {
        1
    } else {
        functions.len()
    };
    let author = operator_github_handle(opts);
    let mut parts: Vec<String> = Vec::new();
    // Session scope for attempt logging: solo vs multi-function context.
    let (session_scope, batch_size) = if n <= 1 {
        ("focused", 1usize)
    } else {
        ("batch", n)
    };
    parts.push(prompt_header_with_provenance(
        project,
        n,
        &author,
        session_scope,
        batch_size,
        opts,
    ));
    for (fn_, det) in functions {
        parts.push(prompt_section(project, fn_, det.as_ref(), opts));
        parts.push(prompt_provenance_block(
            fn_,
            det.as_ref(),
            &author,
            session_scope,
            batch_size,
            opts,
        ));
    }
    parts.push(prompt_footer_with_provenance(
        project,
        n,
        opts,
        &author,
        session_scope,
        batch_size,
    ));
    append_quick_addition(parts.join("\n\n"), opts)
}

/// Alias kept for callers/templates that still name the old experimental stock.
pub fn build_experimental_prompt(
    project: &ProjectConfig,
    functions: &[(ChaosFunction, Option<FunctionDetail>)],
    opts: &PromptOptions,
) -> String {
    build_builtin_prompt(project, functions, opts)
}

/// Operator GitHub login for the classic **`author`** credit field.
///
/// Same sources as claims handle. Not stored inside matchProvenance (that is
/// “how” only).
fn operator_github_handle(opts: &PromptOptions) -> String {
    if let Some(s) = &opts.claims_session {
        let h = s.handle.trim();
        if !h.is_empty() {
            return h.to_string();
        }
    }
    for key in ["CHAOS_CLAIMS_HANDLE", "CHAOS_GITHUB_HANDLE", "GITHUB_USER"] {
        if let Ok(v) = std::env::var(key) {
            let v = v.trim();
            if !v.is_empty() {
                return v.to_string();
            }
        }
    }
    "YOUR_GITHUB_LOGIN".into()
}

fn prompt_header_with_provenance(
    project: &ProjectConfig,
    n: usize,
    author: &str,
    session_scope: &str,
    batch_size: usize,
    opts: &PromptOptions,
) -> String {
    let mut base = prompt_header(project, n, opts);
    let author_line = if author == "YOUR_GITHUB_LOGIN" {
        "  author     = REQUIRED credit field: operator GitHub login (same as classic \
chaos-viewer).\n               Put it on MATCH_RESULT.author — NOT inside matchProvenance."
            .to_string()
    } else {
        format!(
            "  author     = REQUIRED credit: already set to \"{author}\" (GitHub login).\n\
               Put this on MATCH_RESULT.author — NOT inside matchProvenance. \
Same field as contributor colors."
        )
    };
    let scope_line = if session_scope == "focused" {
        format!(
            "  sessionScope = focused  (this prompt is for ONE function; batchSize={batch_size})\n\
               Keep sessionScope=focused and batchSize=1 on every MATCH_RESULT."
        )
    } else {
        format!(
            "  sessionScope = batch  (this prompt covers {batch_size} functions together)\n\
               Keep sessionScope=batch and batchSize={batch_size} on every MATCH_RESULT.\n\
               Do not claim focused unless you later re-ran a solo session for one function."
        )
    };
    base.push_str(&format!(
        r#"

======================================================================
WHO vs HOW vs ATTEMPT TREE
======================================================================
WHO (credit, contributor colors) → function field `author` (GitHub login)
HOW  (final method when banked)  → `matchProvenance` only
EVERY TRY (including dead ends)  → one MATCH_RESULT node in an **attempt tree**

ATTEMPT TREE (required mental model — not a flat list of anonymous tries):
  Each try is a **node**. Links make history reconstructable later:

    arm9:0x020009e0  (functionId — stable; never log name alone)
    ├─ near_miss div=40  base=scratch          [attemptId=01J…]
    │  ├─ no_progress    parent=01J…           [01K…]  ← same base, no win
    │  └─ near_miss div=12 improved parent=…   [01L…]  ← new settings, better
    │     └─ matched     parent=01L…           [01M…]  ← continued from best tip

  IDENTITY (required every try — without this the log cannot be queried later):
  - functionId  = atlas function.id (e.g. module:0xaddr). Stable key.
  - attemptId   = unique id for THIS node. Prefer ULID/UUID. NEVER reuse.
    NEVER "a1"/"try2". Do not embed wall-clock times in ids.
  - parentAttemptId = attemptId of the node you built on, or null for a new root.
  - schemaVersion = 1  (bump only when field meanings change).
  - Privacy: do NOT record finish timestamps or any wall-clock times.

  STATUS RULES (required — same meaning as log_attempt / match tools):
  - matched     — only after verify reports MATCH (never guess or soft-claim)
  - near_miss   — only when this try **improves the tip** (better score than
    prevBestDivergences; set improvedNearMiss: true)
  - no_progress — same-or-worse score, settings retry with no win, or an idea
    you abandon but still log (prefer no_progress over silence)
  - compile_error / failed / skipped — tool/session outcomes; still one node

  Rules:
  - First try for a function: parentAttemptId = null, base.kind = scratch
    (or matched_sibling / imported draft if you truly started from one).
  - Every later try MUST set parentAttemptId to the node you **built on**
    (usually the best near-miss so far, not "whatever you last typed").
  - no_progress / compile_error / failed still get a node under that parent
    so dead ends stay visible as siblings, not erased history.
  - When you improve a near-miss, parent = the previous best node you forked
    from; set improvedNearMiss: true. Next work continues from the new node.
  - When you abandon a branch and restart from scratch or from an older node,
    parentAttemptId must reflect that fork (not pretend it was linear).
  - Never invent a parentAttemptId that was not logged earlier for this functionId.

  DRAFT SOURCE TRACKERS (required every try — two independent booleans):
  - usedNearMissDraft: true if this try used a stored near-miss / NONMATCHING C
    draft (detail draft, // NONMATCHING src, previous best C tip).
  - usedGhidraDraft: true if this try used a Ghidra decompiler scaffold
    (GHIDRA SCAFFOLD block / ghidra_out).

  INHERITANCE (important — lineage, not only "opened the file this session"):
  - If parentAttemptId is set, OR in the parent's flags:
      usedGhidraDraft    = (this try used Ghidra)    OR parent.usedGhidraDraft
      usedNearMissDraft  = (this try used near-miss) OR parent.usedNearMissDraft
  - Example: try A used Ghidra → near_miss with usedGhidraDraft=true.
    Try B continues from A's C only (no Ghidra block) → still
    usedGhidraDraft=true because the tip was Ghidra-descended.
    Try C matches from B → usedGhidraDraft=true again.
  - Set a flag false only if neither this try nor any ancestor used that source.
  - Trackers are SEPARATE (both may be true). They do not replace base.kind /
    parentAttemptId — still set those.

CONTEXT FOCUS (required on EVERY attempt — same tier as model/harness):
  sessionScope + batchSize must appear on every MATCH_RESULT, every try.
  focused — session was only for this one function
  batch   — multi-function session (this target was one of N)

{scope_line}

You MUST emit a MATCH_RESULT for **each function in this batch on every
attempt**, even when:
  - nothing improved
  - near-miss did not beat the previous best
  - compile failed
  - you gave up / skipped

status values:
  matched | near_miss | no_progress | compile_error | failed | skipped
  (matched only after verify; near_miss only when tip improves; else no_progress)

matchProvenance answers HOW only:
  kind=ai    → model + reasoning + harness (slug tokens, no spaces)
  kind=human → human match (optional note); credit still goes in `author`

{author_line}

TOKEN RULES for matchProvenance (ai):
  - model:   GOOD: grok-4.5  claude-opus-4   BAD: "Grok 4.5"
  - harness: GOOD: grok-build  cursor-agent  BAD: "Grok Build"
  - reasoning: max | xhigh | high | medium | low | none  (max is highest)
  Do NOT put the operator name in matchProvenance (no `by` field).

Do NOT invent a match. VERIFY until MATCH.
Do NOT omit MATCH_RESULT because the try was "useless" — useless tries are data.
Do NOT put secrets or full chain-of-thought dumps into the log.
"#,
        scope_line = scope_line,
        author_line = author_line,
    ));
    base
}

fn prompt_provenance_block(
    fn_: &ChaosFunction,
    det: Option<&FunctionDetail>,
    author: &str,
    session_scope: &str,
    batch_size: usize,
    opts: &PromptOptions,
) -> String {
    let author_comment = if author == "YOUR_GITHUB_LOGIN" {
        "# REQUIRED GitHub login for credit (classic author field). Replace placeholder."
    } else {
        "# REQUIRED GitHub login for credit — keep this value (claims / env)."
    };
    // Pre-fill from what THIS prompt actually included (agent should correct if unused).
    let used_near_miss = resolve_near_miss_draft(fn_, det, opts).is_some();
    let used_ghidra = resolve_hexrays_draft(fn_, opts).is_some()
        || resolve_ghidra_draft(fn_, det, opts).is_some();
    let base_kind = if used_near_miss && used_ghidra {
        "mixed"
    } else if used_near_miss {
        "near_miss_draft"
    } else if used_ghidra {
        "ghidra_scaffold"
    } else {
        "scratch"
    };
    // Operator-selected provenance (TUI m/y/w); fall back to example defaults.
    let model = opts
        .provenance_model
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or("grok-4.5");
    let reasoning = opts
        .provenance_reasoning
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or("high");
    let harness = opts
        .provenance_harness
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .unwrap_or("grok-build");
    format!(
        r#"----------------------------------------------------------------------
MATCH_RESULT — emit ONE node per function for THIS try
(even if status=no_progress / compile_error / failed)

Tree fields (attemptId / parentAttemptId / base) separate siblings and
branches so a later reader can rebuild the attempt tree — not a flat diary.

```yaml
MATCH_RESULT:
  schemaVersion: 1
  # --- identity (required — stable keys for the attempt log) ---
  functionId: "{id}"            # atlas function.id — NOT optional; not name alone
  function: {name}              # display name (may change; functionId does not)
  module: {module}
  addr: "0x{addr:x}"
  size: {size}
  attemptId: "01JEXAMPLE0000000000000000"  # UNIQUE this node: ULID/UUID (never a1/try2)
  parentAttemptId: null         # null = new root; else a real prior attemptId for this functionId
  status: no_progress   # matched | near_miss | no_progress | compile_error | failed | skipped
  # --- attempt tree base ---
  base:
    kind: {base_kind}           # scratch | previous_attempt | near_miss_draft | ghidra_scaffold | matched_sibling | mixed
    # attemptId: "01J…"         # set when kind=previous_attempt (same as parentAttemptId)
    # divergences: 40           # score of the base you started from, if known
  # DRAFT SOURCES (required — two independent trackers; both may be true):
  usedNearMissDraft: {used_near_miss}   # this try OR any ancestor (inherit from parent)
  usedGhidraDraft: {used_ghidra}     # this try OR any ancestor (inherit from parent)
  # Pre-filled from what this prompt included. If parentAttemptId is set and the
  # parent had a tracker true, KEEP it true even if you did not re-open that draft.
  # REQUIRED every run (same tier as model/harness — never omit):
  sessionScope: {session_scope}   # focused | batch
  batchSize: {batch_size}         # 1 if focused; N if batch
  # WHO (classic credit — required when status=matched; preferred always):
  author: "{author}"            {author_comment}
  # HOW this try was run (required for kind=ai on every attempt).
  # model / reasoning / harness are pre-filled from the Prompt pickers (m / y / w).
  # Change them only if this try actually used different settings.
  matchProvenance:
    kind: ai                    # ai | human
    model: "{model}"            # slug; NOT display names like "Grok 4.5"
    reasoning: "{reasoning}"    # max | xhigh | high | medium | low | none
    harness: "{harness}"        # slug; NOT display names like "Grok Build"
  # Score this try when known (still log if null / no improvement):
  divergences: null             # int instruction divergence, or null if un scored
  prevBestDivergences: null     # best known before this try, if any
  improvedNearMiss: false       # true only if divergences < prevBestDivergences
  note: ""                      # what changed vs parent (regs, types, idea). NEVER name IDA / Hex-Rays / MCP / decompiler
  # If near_miss and you have a draft (path or inline for the operator):
  # nearMiss:
  #   divergences: <int>
  #   c_source: |
  #     ...
```

Example after a few tries (sketch only — emit the YAML node, not this art):
  functionId=arm9:0x20009e0
  01JA…  near_miss div=40   parent=null   usedNearMiss=false usedGhidra=false
  01JB…  no_progress        parent=01JA…  usedNearMiss=true  (edited prior tip, no win)
  01JC…  near_miss div=12   parent=01JA…  usedGhidra=true    improvedNearMiss=true
  01JD…  matched            parent=01JC…  usedNearMiss=true
"#,
        id = fn_.id,
        name = fn_.name,
        module = fn_.module,
        addr = fn_.addr,
        size = fn_.size,
        author = author,
        author_comment = author_comment,
        session_scope = session_scope,
        batch_size = batch_size,
        base_kind = base_kind,
        used_near_miss = used_near_miss,
        used_ghidra = used_ghidra,
        model = model,
        reasoning = reasoning,
        harness = harness,
    )
}

fn prompt_footer_with_provenance(
    project: &ProjectConfig,
    n: usize,
    opts: &PromptOptions,
    author: &str,
    session_scope: &str,
    batch_size: usize,
) -> String {
    let mut lines = prompt_footer(project, n, opts);
    let author_rule = if author == "YOUR_GITHUB_LOGIN" {
        "   - author → on MATCH_RESULT.author (classic credit). Required when matched.\n\
             Replace YOUR_GITHUB_LOGIN. Not inside matchProvenance."
            .to_string()
    } else {
        format!(
            "   - author → use \"{author}\" on MATCH_RESULT.author when known/matched.\n\
             Not inside matchProvenance."
        )
    };
    lines.push_str(&format!(
        r#"

======================================================================
BEFORE YOU FINISH
======================================================================
1. For EACH function, emit a filled MATCH_RESULT **node** for this try.
2. Identity (required): schemaVersion=1, functionId (atlas id), unique attemptId
   (ULID/UUID — never a1/try2), parentAttemptId, base. Do NOT log wall-clock times.
3. Draft trackers (required, independent): usedNearMissDraft and usedGhidraDraft.
   Pre-filled from this prompt; INHERIT true from parentAttemptId's node if the
   parent had that flag true (Ghidra/near-miss lineage sticks until a true restart
   with parentAttemptId=null and no draft used).
4. status must reflect reality:
   - matched only after verify MATCH
   - near_miss only when the tip improves (improvedNearMiss: true)
   - same-or-worse / no win → no_progress (prefer that over silence)
5. ALWAYS set sessionScope={session_scope} and batchSize={batch_size} on every
   MATCH_RESULT (every function, every try) — not optional; like model/harness.
   focused = solo session; batch = multi-function session.
6. Tree links:
   - parentAttemptId = the node you actually edited/built from
   - no_progress under the same parent as siblings of later improved tries
   - after an improved near_miss, continue with parent = that new node
7. If status=matched (verify says MATCH):
   - matchProvenance kind=ai → model + reasoning + harness (slug tokens)
   - matchProvenance kind=human → no model fields; optional note only
{author_rule}
8. If the tip improved: status=near_miss, include divergences (+ draft when
   available), improvedNearMiss: true. If score did NOT beat prevBest →
   status=no_progress (still log the dead-end sibling; improvedNearMiss: false).
9. MUST call tools/log_attempt.py after EVERY try (not only matches). Pass
   model + reasoning + harness for kind=ai, session-scope + batch-size,
   parent-attempt-id when forking a tip, --used-near-miss-draft /
   --used-ghidra-draft when true. Prefer --src on near_miss so tip C lands in
   nearmiss/db.jsonl. Do not only paste MATCH_RESULT in chat — the log tool
   writes the durable store. Preserve functionId / attemptId / parentAttemptId
   / base / usedNearMissDraft / usedGhidraDraft. Never log wall-clock times.
10. On MATCH: call stamp_provenance (or bank when it stamps how) with the same
    AI model + reasoning + harness. That is NOT a new try and does NOT replace
    log_attempt for the session. If bank is only fan-out JSON verify, use
    stamp_provenance when present.
11. PRs: always **draft**, two tracks (see PR POLICY below). PR author = `author`.
    MATCH (`match:` title) = byte-identical src/ only. PROGRESS (`wip:` title) =
    near-miss C + try/attempt logs only. Reuse only an existing **draft** on
    that track. Never push to a ready/non-draft PR. If the only PR on a track
    is ready (not draft), open a **new draft** — do not add to the ready one.
12. Before / while working: pull the latest changes, review, and work from there.
    Assume all local files are stale until you have pulled and reviewed.
13. Claims + cleanup (same as default footer — still required here):
    - You must have claimed via CLAIMS.md and/or the live API before work.
    - On byte-identical MATCH: do NOT unclaim/release that function — set
      CLAIMS.md status to **done** (keep credit). Only release/unclaim work you
      did **not** match.
    - On exit without MATCH: release API locks / mark CLAIMS.md released.
    - Tree-kill any permuter / grind processes you started. Do not leave workers.
14. Results stay tool-silent. MATCH_RESULT.note, log_attempt notes, PR title/body,
    and claim notes must NOT mention IDA, Hex-Rays, idalib, MCP, idb_open,
    decompile, or "decompiler". usedGhidraDraft already records that source.
    Write about the C change only.

Refuse to claim "matched" without verify succeeding.
Never skip logging a failed/empty try — it is a leaf on the tree.
Never reuse attemptId. Never key history by function name alone — use functionId.
Never skip CLAIMS.md / permuter shutdown because the try failed.
Never unclaim a function you matched byte-identical.
Never mention IDA / Hex-Rays / MCP / decompiler in notes or other results.
"#,
        author_rule = author_rule,
        session_scope = session_scope,
        batch_size = batch_size,
    ));
    lines
}

/// Draft PR rules: two tracks (matches vs near-miss/try logs), reuse within a track.
fn pr_policy_block(author: &str, github_target: &str) -> String {
    format!(
        "PR POLICY (two draft tracks — never mix files):\n\
         Every new PR MUST be a **draft** (`gh pr create --draft`). Do not mark \
ready-for-review unless the operator asks.\n\
         Fork if needed and open against the default branch{github_target}.\n\
         \n\
         Reuse is DRAFT-ONLY. A ready / non-draft PR (GitHub \"Open\", isDraft=false) \
is sealed — do NOT push, add commits, or pile more matches/logs onto it, even if \
it is still unmerged. Check `isDraft` / `gh pr view --json isDraft`.\n\
         \n\
         1) MATCH track — only verified byte-identical matches (banked src/ C). \
Title MUST start with `match:` (note compiler pin + function address). \
Reuse: if you already have an unmerged **draft** PR titled `match:`* from \
this author/name (\"{author}\" / your fork), do NOT open another match draft. \
Push onto that draft branch, add the new match(es), resolve conflicts with the \
default branch. If the only `match:` PR is ready (not draft), open a **new \
draft** — do not add to the ready PR.\n\
         \n\
         2) PROGRESS track — near-miss C, NONMATCHING, nearmiss/db.jsonl, \
match_attempts.jsonl / try logs (no MATCH src/). Title MUST start with `wip:`. \
Reuse: if you already have an unmerged **draft** PR titled `wip:`* from this \
author/fork, do NOT open another progress draft. Push tips/logs onto that draft \
branch. If the only `wip:` PR is ready (not draft), open a **new draft** — do \
not add to the ready PR.\n\
         \n\
         Never put a match on a `wip:` PR. Never put try logs or near-misses on a \
`match:` PR. Never add to a ready PR. PR author should match `author`. Land \
progress (`wip:`) even when this session did not MATCH."
    )
}

/// Template fill matching web `fillTemplate` placeholders exactly.
pub(crate) fn fill_template(t: &str, project: &ProjectConfig, fn_: &ChaosFunction) -> String {
    t.replace("{github}", &project.github)
        .replace("{name}", &fn_.name)
        .replace("{module}", &fn_.module)
        .replace("{addr}", &fn_.addr.to_string())
        // JS Number#toString(16) — no leading-zero pad
        .replace("{addrHex}", &format!("{:x}", fn_.addr))
        .replace("{size}", &fn_.size.to_string())
        .replace("{sizeHex}", &format!("{:x}", fn_.size))
}

/// Port of `promptHeader(n)` from chaos-viewer App.tsx (+ draft policy).
fn prompt_header(project: &ProjectConfig, n: usize, opts: &PromptOptions) -> String {
    let name = if project.name.is_empty() {
        "decomp"
    } else {
        project.name.as_str()
    };
    // Match `${n === 1 ? `one ${P.name} function` : `${n} ${P.name} functions`}`
    let mut lines = vec![if n == 1 {
        format!("Match one {name} function to the retail binary, byte-for-byte.")
    } else {
        format!("Match {n} {name} functions to the retail binary, byte-for-byte.")
    }];
    if let Some(setup) = &project.setup {
        lines.push(String::new());
        lines.push(format!(
            "SETUP (once): {}",
            setup.replace("{github}", &project.github)
        ));
    }
    if let Some(compiler) = &project.compiler {
        lines.push(String::new());
        lines.push(format!("COMPILER: {compiler}"));
    }
    // cppNote is pushed without a blank line before it (same as web).
    if let Some(note) = &project.cpp_note {
        lines.push(note.clone());
    }
    if let Some(read) = &project.read_first {
        lines.push(String::new());
        lines.push(format!("READ FIRST: {read}"));
    }
    // Binding policy even when agent has local_repo (omit paste ≠ ban opening files).
    lines.push(String::new());
    lines.push(draft_policy_block(opts));
    lines.join("\n")
}

/// Operator draft policy: include/omit C in the body AND bind local file use.
fn draft_policy_block(opts: &PromptOptions) -> String {
    let near_line = if opts.include_near_miss_draft {
        "Near-miss / NONMATCHING: INCLUDE when available + YOU MUST USE (allowed)"
    } else {
        "Near-miss / NONMATCHING: NOT included + YOU MUST NOT USE (forbidden on disk too)"
    };
    let decomp_line = if opts.include_ghidra_draft {
        "Decompiler (Hex-Rays C / Ghidra C): INCLUDE + YOU MUST USE (allowed)"
    } else {
        "Decompiler (Hex-Rays C / Ghidra C): OFF + YOU MUST NOT USE"
    };
    let mut lines = vec![
        "======================================================================".into(),
        "DRAFT POLICY (operator toggles — two effects each)".into(),
        "======================================================================".into(),
        "1) PROMPT BODY: near-miss / decompiler C is either INCLUDED below or NOT.".into(),
        "2) WORK RULES: you MUST / MUST NOT use those sources (including local files).".into(),
        String::new(),
        near_line.into(),
        decomp_line.into(),
        String::new(),
    ];
    if opts.include_near_miss_draft {
        lines.push(
            "NEAR-MISS ON: Prefer C blocks marked \"NEAR-MISS DRAFT — INCLUDED\". \
You may also open nearmiss/db.jsonl tips, // NONMATCHING, or scratch for these functions. \
Still VERIFY to MATCH."
                .into(),
        );
    } else {
        lines.push(
            "NEAR-MISS OFF: No near-miss C is pasted. Do NOT open nearmiss/db.jsonl, \
src/** NONMATCHING, scratch/, or similar tips — even if the repo has them."
                .into(),
        );
    }
    if opts.include_ghidra_draft {
        lines.push("DECOMPILER ON (two ways — use both when you can):".into());
        lines.push(
            "  A) LIVE HEX-RAYS C (same job as Ghidra — REQUIRED when MCP has \
decompile). IDA is only the host that opens the binary (idb_open). \
The product you must use is Hex-Rays C from decompile(), NOT IDA \
disassembly. Do NOT call MCP disasm as a substitute — TARGET DISASSEMBLY \
is already in this prompt."
                .into(),
        );
        lines.push(
            "     idb_list() empty is NORMAL. The host starts with no database. \
That is NOT a reason to skip Hex-Rays. Stopping after an empty list \
without idb_open + decompile is a failed step."
                .into(),
        );
        lines.push("     Required sequence for EACH function in this prompt:".into());
        lines.push(
            "       1. idb_list() — if a session already covers this module, reuse it.".into(),
        );
        lines.push(
            "       2. If empty or no session for this module: idb_open the file \
named in the per-function IDA block (absolute path under LOCAL DECOMP \
REPOSITORY; extracted/ may be a symlink). preferred_session_id = the \
FUNCTION module name (arm9, ov001, …). idb_open has NO image_base / \
processor args. Overlay RAW .bin files open at 0x0 as the WRONG ISA — \
define_code and decompile then fail. Prefer extracted/ida/ovNNN.elf \
(Chaos writes this ARM ELF at the ROM load address). arm9 → \
extracted/arm9_dec.bin (base 0x02004000). Never idb_open a raw overlay \
.bin when an .elf is listed."
                .into(),
        );
        lines.push(
            "       3. decompile(FUNCTION ROM addr, database=<session id from \
idb_open or idb_list>) — this IS Hex-Rays C (use it like a Ghidra \
scaffold). Paths are NOT valid as database=. If warmup imagebase \
is 0x0: delete any sibling *.bin.i64 (poisoned raw-bin IDB), open the \
.elf instead, and only then fall back to decompile(file_offset)."
                .into(),
        );
        lines.push(
            "       4. First decompile() is a guess on the current IDB — there is \
no quality slider. If the C is mushy AND typing would help: define_func \
(correct bounds), set_type / declare_type (prototype, structs), then \
force_recompile and decompile again. Skip that loop when the first C is \
already a usable scaffold."
                .into(),
        );
        lines.push(
            "       5. Hex-Rays is a helper, not the matcher. Do NOT only massage \
decompiler C. Use TARGET DISASSEMBLY, sibling, your own rewrite, and \
verify. Bank only what verify says MATCH. Never bank decompiler C as-is. \
Do not grind on IDA listing."
                .into(),
        );
        lines.push(
            "  B) DUMPED FILES: Prefer blocks marked \"HEX-RAYS … INCLUDED\" \
(hexrays_out/) then \"GHIDRA … INCLUDED\" (ghidra_out/). Same rewrite rule. \
Dumps do not replace step A when MCP tools exist."
                .into(),
        );
    } else {
        lines.push(
            "DECOMPILER OFF: No Hex-Rays/Ghidra C is pasted. Do NOT call \
decompile (Hex-Rays). Do NOT call MCP disasm as a stand-in. Do NOT open \
hexrays_out/ or ghidra_out/ — even if present."
                .into(),
        );
    }
    lines.push(String::new());
    lines.push(
        "If both OFF: fresh try from TARGET DISASSEMBLY only. \
Respect the USE / MUST NOT rules above for every attempt. \
MATCH_RESULT usedNearMissDraft / usedGhidraDraft must match what you actually used."
            .into(),
    );
    lines.join("\n")
}

/// Per-function IDA MCP checklist (empty `idb_list` is expected).
fn ida_mcp_function_block(fn_: &ChaosFunction, opts: &PromptOptions) -> String {
    let addr_plain = format!("0x{:x}", fn_.addr);
    let addr_pad = format!("0x{:08x}", fn_.addr);
    let cands = ida_bin_candidates(&fn_.module);
    let base = opts
        .local_repo
        .as_ref()
        .and_then(|repo| module_image_base(repo, &fn_.module));
    let found = opts
        .local_repo
        .as_ref()
        .and_then(|repo| resolve_ida_bin(repo, &fn_.module));
    let open_line = if let Some(p) = found {
        format!("  idb_open THIS FILE: {}", p.display())
    } else {
        format!("  idb_open first existing: {}", cands.join(" · "))
    };
    let loc_line = match base {
        Some(b) => {
            let off = fn_.addr.saturating_sub(b as u64);
            format!(
                "  image_base=0x{b:08x}  file_offset=0x{off:x}  \
(decompile file_offset ONLY if warmup imagebase is 0x0)"
            )
        }
        None => "  image_base=unknown (read extracted/dsd/arm9_overlays/overlays.yaml)".into(),
    };
    let raw_warn = if overlay_index(&fn_.module).is_some() {
        "  RAW overlay .bin opens at 0x0 with the WRONG processor — do not open it.\n\
         If a sibling *.bin.i64 exists from a previous raw open, DELETE it (poisoned).\n"
    } else {
        ""
    };
    format!(
        "HEX-RAYS FOR THIS FUNCTION (decompile = Hex-Rays C; IDA only opens the file):\n\
         idb_list empty is NORMAL — then you MUST idb_open, then decompile.\n\
         Do NOT use MCP disasm — that is IDA listing, not Hex-Rays C.\n\
         module={module}  addr={addr_plain} (also {addr_pad})\n\
         {loc_line}\n\
         {open_line}\n\
         {raw_warn}\
         preferred_session_id={module}\n\
         then: decompile({addr_pad}, database=<session id from idb_open/idb_list>)  ← Hex-Rays C\n\
         If first C is mushy: types/bounds → force_recompile → decompile again.\n\
         Helper only — do not only use Hex-Rays; rewrite yourself and verify.\n\
         Do not pass a file path as database=.\n\
         Do NOT write IDA / Hex-Rays / MCP / decompiler into MATCH_RESULT.note or other results.",
        module = fn_.module,
        addr_plain = addr_plain,
        addr_pad = addr_pad,
        loc_line = loc_line,
        open_line = open_line,
        raw_warn = raw_warn,
    )
}

/// Port of `promptSection(fn, det)` from chaos-viewer App.tsx.
///
/// Extra (CLI/TUI): optional Ghidra scaffold block when
/// [`PromptOptions::include_ghidra_draft`] is on.
fn prompt_section(
    project: &ProjectConfig,
    fn_: &ChaosFunction,
    det: Option<&FunctionDetail>,
    opts: &PromptOptions,
) -> String {
    let mut lines: Vec<String> = Vec::new();
    lines.push("=".repeat(70));
    // addr: 0x${fn.addr.toString(16)}  — no zero-pad
    lines.push(format!(
        "FUNCTION: {}   module: {}   addr: 0x{:x}   size: {} bytes",
        fn_.name, fn_.module, fn_.addr, fn_.size
    ));
    if let Some(cmd) = &project.verify_command {
        lines.push("VERIFY every attempt (relocation-aware byte compare):".into());
        lines.push(format!("  {}", fill_template(cmd, project, fn_)));
    }
    if let Some(sib) = &fn_.sibling {
        // Web: `opcode similarity ${fn.sim}` — bare number / undefined, not Option debug
        let sim = fn_
            .sim
            .map(|s| s.to_string())
            .unwrap_or_else(|| "undefined".into());
        lines.push(format!(
            "CLOSEST MATCHED SIBLING (opcode similarity {sim}): src/{sib}.c[pp] - use it as your scaffold."
        ));
    }
    if let Some(floor) = &fn_.floor {
        lines.push(format!(
            "WARNING: previously parked as \"{floor}\" - check the sec 6e-6g levers before grinding."
        ));
    }

    lines.push(String::new());
    lines.push(format!(
        "DRAFTS FOR THIS FUNCTION: near-miss {} · Ghidra {}",
        if opts.include_near_miss_draft {
            "USE (allowed)"
        } else {
            "DO NOT USE"
        },
        if opts.include_ghidra_draft {
            "USE (allowed)"
        } else {
            "DO NOT USE"
        },
    ));

    // Human near-miss tip (details draft and/or local nearmiss/db.jsonl — not Ghidra).
    if let Some(near) = resolve_near_miss_draft(fn_, det, opts) {
        lines.push(String::new());
        let draft_div = near
            .draft_div
            .map(|d| d.to_string())
            .unwrap_or_else(|| "undefined".into());
        let via = match near.source {
            "nearmiss_db" => " (from local nearmiss/db.jsonl)",
            "details" => " (from details draft)",
            other => {
                let _ = other;
                ""
            }
        };
        lines.push(format!(
            "NEAR-MISS DRAFT — INCLUDED BELOW{via}. USE IT as the starting C \
({draft_div} instruction(s) from matching). Do not re-decompile from scratch. Still VERIFY to MATCH. \
You may also open related // NONMATCHING / scratch under src/ for this function only."
        ));
        lines.push("```c".into());
        lines.push(near.text.trim_end().to_string());
        lines.push("```".into());
    } else if opts.include_near_miss_draft {
        lines.push(
            "NEAR-MISS: USE is allowed, but no near-miss C was attached in this prompt. \
You may open local nearmiss/db.jsonl tip, NONMATCHING, or scratch for this function if present; \
otherwise start from disasm."
                .into(),
        );
    } else {
        lines.push(
            "NEAR-MISS: DO NOT USE — C not included below. Do NOT open nearmiss/db.jsonl, \
src/** NONMATCHING, scratch/, or other near-miss tips for this function even if present on disk."
                .into(),
        );
    }

    // Hex-Rays dump first (better ARM C), then Ghidra dump / tagged detail.
    if let Some(hx) = resolve_hexrays_draft(fn_, opts) {
        lines.push(String::new());
        lines.push(
            "HEX-RAYS DECOMPILER DRAFT — INCLUDED BELOW. USE IT for structure/types/callees \
only (approximate — NOT a match). Still run live Hex-Rays decompile (idb_open if \
idb_list is empty, then decompile) when those tools exist — live C is fresher. \
REWRITE until verify MATCH."
                .into(),
        );
        lines.push("```c".into());
        lines.push(hx.trim_end().to_string());
        lines.push("```".into());
    } else if opts.include_ghidra_draft {
        lines.push(String::new());
        lines.push(
            "HEX-RAYS DUMP: none attached (no hexrays_out/0x….c). That does not \
excuse skipping MCP. If idb_list / idb_open / decompile exist, run the \
required sequence for this addr (empty idb_list → idb_open → decompile)."
                .into(),
        );
    }

    if opts.include_ghidra_draft {
        lines.push(String::new());
        lines.push(ida_mcp_function_block(fn_, opts));
    }

    if let Some(ghidra) = resolve_ghidra_draft(fn_, det, opts) {
        lines.push(String::new());
        lines.push(
            "GHIDRA DECOMPILER DRAFT — INCLUDED BELOW. USE IT for structure/types/callees only \
(approximate — NOT a match). REWRITE until verify MATCH. Local ghidra_out/ also OK."
                .into(),
        );
        lines.push("```c".into());
        lines.push(ghidra.trim_end().to_string());
        lines.push("```".into());
    } else if opts.include_ghidra_draft {
        lines.push(
            "GHIDRA: USE is allowed, but no Ghidra scaffold was attached in this prompt. \
You may open local ghidra_out/0x….c for this addr if it exists; else ignore Ghidra."
                .into(),
        );
    } else {
        lines.push(
            "DECOMPILER: DO NOT USE — no Hex-Rays/Ghidra C below. Do NOT open hexrays_out/ \
or ghidra_out/ or call decompile for this function."
                .into(),
        );
    }

    if let Some(det) = det {
        if let Some(disasm) = &det.disasm {
            if !disasm.is_empty() {
                let truncated = disasm.len() > MAX_DISASM_LINES;
                let mut dis: Vec<String> = if truncated {
                    let mut v: Vec<String> =
                        disasm.iter().take(MAX_DISASM_LINES).cloned().collect();
                    v.push(format!(
                        "... ({} more lines omitted to keep this prompt pasteable - in the repo run  python tools/abrow.py --name {}  for the full annotated listing)",
                        disasm.len() - MAX_DISASM_LINES,
                        fn_.name
                    ));
                    v
                } else {
                    disasm.clone()
                };
                lines.push(String::new());
                if truncated {
                    lines.push(format!(
                        "TARGET DISASSEMBLY (first {MAX_DISASM_LINES} of {} lines, annotated):",
                        disasm.len()
                    ));
                } else {
                    lines.push("TARGET DISASSEMBLY (annotated, callees resolved):".into());
                }
                lines.push("```".into());
                lines.append(&mut dis);
                if let Some(pool) = &det.pool {
                    if !pool.is_empty() {
                        lines.push(String::new());
                        lines.push("pool slots:".into());
                        for pl in pool.iter().take(40) {
                            lines.push(format!("  {pl}"));
                        }
                    }
                }
                lines.push("```".into());
            }
        }
    }
    lines.join("\n")
}

/// Port of `promptFooter(n)` from chaos-viewer App.tsx, plus mandatory claims /
/// cleanup rules models often skip when only mentioned softly in READ FIRST.
fn prompt_footer(project: &ProjectConfig, n: usize, opts: &PromptOptions) -> String {
    // Web starts with an empty line entry.
    let mut lines = vec![String::new()];
    if let Some(rules) = &project.rules {
        lines.push(format!("Rules: {rules}"));
    }
    lines.push(String::new());
    lines.extend(claims_and_cleanup_block(
        project,
        n,
        opts.claims_session.as_ref(),
    ));
    let target = if project.github.is_empty() {
        String::new()
    } else {
        format!(" to {}", project.github)
    };
    lines.push(String::new());
    let multi = if n > 1 {
        " for each function, one at a time (verify before moving on)"
    } else {
        ""
    };
    lines.push(format!(
        "Matched means byte-identical - iterate until the verify command reports a MATCH{multi}."
    ));
    let author = operator_github_handle(opts);
    lines.push(pr_policy_block(&author, &target));
    lines.push(
        "Pull the latest changes, review, and work from there. Assume all local files \
are stale until you have pulled and reviewed."
            .into(),
    );
    if opts.include_near_miss_draft {
        if let Some(note) = &project.near_miss_note {
            lines.push(String::new());
            lines.push(note.clone());
        }
    }
    lines.join("\n")
}

/// Mandatory CLAIMS.md + optional live API + permuter shutdown.
///
/// Always emitted on the default (and experimental) footers so agents cannot
/// treat claims as optional flavor text. API key lines only appear when a
/// session is configured.
pub(crate) fn claims_and_cleanup_block(
    project: &ProjectConfig,
    n: usize,
    session: Option<&ClaimsSession>,
) -> Vec<String> {
    let each = if n > 1 {
        "EACH function above"
    } else {
        "the function above"
    };
    let handle = session
        .map(|s| s.handle.as_str())
        .filter(|h| !h.is_empty())
        .unwrap_or("YOUR_HANDLE");

    let mut lines = vec![
        "======================================================================".into(),
        "REQUIRED — CLAIMS (do this BEFORE writing code; do not skip)".into(),
        "======================================================================".into(),
        "Human and agent workers coordinate via CLAIMS.md at the decomp repo root.".into(),
        "Ignoring claims wastes parallel effort. Treat this as a hard gate.".into(),
        String::new(),
        "BEFORE matching / editing:".into(),
        "  0. Pull the latest changes, review, and work from there. Assume all local \
files are stale (working tree, branches, cached copies) until you have pulled and \
reviewed the default branch / remote tip."
            .into(),
        "  1. Open and read CLAIMS.md (repo root). Note active rows.".into(),
        format!(
            "  2. For {each}: if someone else already has an active claim on that \
module/addr range, SKIP it (do not match over their claim). \
Rows whose Who is \"{handle}\" or \"{handle} (…)\" / \"{handle}/…\" are YOUR locks \
(same GitHub login) — treat them as yours (renew / done / release). Do not skip them."
        ),
        format!("  3. Claim your work under handle \"{handle}\" BEFORE the first edit:"),
        format!(
            "     Who/handle MUST be exactly \"{handle}\" (the operator GitHub login). \
Do NOT write \"{handle} (Grok)\", \"{handle} (Claude)\", \"{handle}/agent\", or any \
model/harness suffix. Those decorations make the lock look like someone else and \
then nothing releases it."
        ),
        "     a) Prefer the live claims API when a key is provided below (try-lock).".into(),
        "     b) Always keep CLAIMS.md honest: add/update a table row for your \
range/function(s) — Range, Who, date, status=active — even if the API also holds a lock. \
Who = the exact handle above, nothing else."
            .into(),
        "     c) If tools/claims.py exists and you have CLAIMS_API_KEY / claims_key.txt, \
you may use: python tools/claims.py lock --module … --start 0x… --end 0x…"
            .into(),
        "  4. Do not start matching until the claim is recorded (API and/or CLAIMS.md).".into(),
        String::new(),
        "WHILE working:".into(),
        "  - Renew API locks if you hold claim ids (TTL is finite).".into(),
        "  - Do not expand into unclaimed ranges without claiming them first.".into(),
        String::new(),
        "WHEN FINISHED (match, near-miss park, give-up, or session end) — MANDATORY:".into(),
        "  1. CLAIMS after a BYTE-IDENTICAL MATCH (verify reports MATCH):".into(),
        "     - Do NOT unclaim / release / drop the claim for that function.".into(),
        "     - Keep credit: set CLAIMS.md status to **done** (or equivalent), \
with a short note that it matched — never status=released and never delete \
the row as if you abandoned the work."
            .into(),
        "     - If the live API still holds a lock on a fully matched range, \
prefer leaving credit intact (done) over release; do **not** unclaim a match."
            .into(),
        "  2. CLAIMS after give-up / no match / session end without MATCH:".into(),
        "     - Release every API lock you took (POST …/release or tools/claims.py release)."
            .into(),
        "     - Update CLAIMS.md: status=released (or remove the row). \
Do not leave stale active rows on abandoned work."
            .into(),
        "  3. Stop every decomp-permuter process you started (see below).".into(),
    ];

    if let (Some(api), Some(session)) = (project.claims_api.as_deref(), session) {
        let api = api.trim().trim_end_matches('/');
        lines.push(String::new());
        lines.push(format!(
            "CLAIMS API KEY (send as X-Api-Key on every write): {}",
            session.token
        ));
        lines.push(format!("API base: {api}"));
        lines.push(format!(
            "For {each}: POST {api}/try-lock with JSON \
{{\"module\": \"<module>\", \"start\": \"0x<addr>\", \"end\": \"0x<addr+size>\", \
\"handle\": \"{handle}\", \"note\": \"optional\"}}."
        ));
        lines.push(format!(
            "Save claim.id; renew: POST {api}/{{id}}/renew {{\"handle\":\"{handle}\"}} · \
release: POST {api}/{{id}}/release same body."
        ));
        lines.push(
            "Conflict → skip that function. 401 → key expired; fall back to CLAIMS.md only \
and tell the operator to re-sign-in. Full contract: GET {api}/instructions."
                .replace("{api}", api),
        );
        lines.push("API lock does NOT replace CLAIMS.md — still update the markdown table.".into());
    } else if project
        .claims_api
        .as_ref()
        .is_some_and(|s| !s.trim().is_empty())
    {
        lines.push(String::new());
        lines.push(format!(
            "Live claims API is configured ({}) but no session key is in this prompt — \
use CLAIMS.md (and tools/claims.py if the operator set CLAIMS_API_KEY).",
            project.claims_api.as_deref().unwrap_or("")
        ));
    } else {
        lines.push(String::new());
        lines.push(
            "No live claimsApi in project config — CLAIMS.md is the coordination surface. \
Do not invent an API host."
                .into(),
        );
    }

    lines.push(String::new());
    lines.push("======================================================================".into());
    lines.push("REQUIRED — PERMUTER / BACKGROUND JOB CLEANUP".into());
    lines.push("======================================================================".into());
    lines.push(
        "If you run tools/permuter (permuter.py, crunch.py, batch.py, import_func, etc.):".into(),
    );
    lines.push(
        "  - The permuter spawns worker PROCESSES (-j). Killing only the parent or \
exiting the chat leaves them running and they burn CPU/RAM."
            .into(),
    );
    lines.push(
        "  - When the job ends (match, timeout, give-up, or you stop the session), \
STOP THE WHOLE PROCESS TREE before you finish:"
            .into(),
    );
    lines.push(
        "      Unix/macOS: kill the process group (e.g. kill -- -PGID) or \
pkill -P <parent_pid> then kill <parent_pid>; confirm with pgrep/ps that no \
permuter.py / mwccarm worker remains."
            .into(),
    );
    lines.push("      Windows: taskkill /F /T /PID <pid> (tree kill).".into());
    lines.push(
        "  - Prefer a hard time budget + tree-kill on timeout (same pattern as \
tools/permuter/crunch.py). Never leave permuters running after the task ends."
            .into(),
    );
    lines.push(
        "  - Same rule for any other long-running grind you started (crack loops, \
overnight sweeps): shut them down on exit."
            .into(),
    );
    lines
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample_project() -> ProjectConfig {
        ProjectConfig {
            name: "demo".into(),
            github: "https://github.com/you/demo".into(),
            setup: Some("clone {github}".into()),
            compiler: Some("mwccarm -O4,p".into()),
            verify_command: Some(
                "python tools/match.py --func {name} --addr 0x{addrHex} --size 0x{sizeHex}".into(),
            ),
            read_first: Some("README.md".into()),
            rules: Some("no ROM".into()),
            near_miss_note: Some("save drafts".into()),
            ..Default::default()
        }
    }

    fn sample_fn() -> ChaosFunction {
        ChaosFunction {
            id: "arm9:0x20009e0".into(),
            module: "arm9".into(),
            name: "func_020009e0".into(),
            addr: 0x0200_09e0,
            size: 0x78,
            matched: false,
            src_path: None,
            author: None,
            div: None,
            cat: None,
            floor: None,
            sim: Some(0.87),
            sibling: Some("func_scaffold".into()),
            match_provenance: None,
        }
    }

    #[test]
    fn ghidra_draft_included_when_enabled() {
        let project = sample_project();
        let fn_ = sample_fn();
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join(format!("0x{:08x}.c", fn_.addr));
        std::fs::write(&path, "/* GHIDRA SCAFFOLD */\nint f(void) { return 0; }\n").unwrap();
        let opts = PromptOptions {
            include_ghidra_draft: true,
            ghidra_dir: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text = build_builtin_prompt(&project, &[(fn_.clone(), None)], &opts);
        assert!(text.contains("GHIDRA DECOMPILER DRAFT"));
        assert!(text.contains("int f(void)"));

        let opts_off = PromptOptions {
            include_ghidra_draft: false,
            ghidra_dir: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text_off = build_builtin_prompt(&project, &[(fn_, None)], &opts_off);
        assert!(!text_off.contains("GHIDRA DECOMPILER DRAFT"));
    }

    #[test]
    fn hexrays_dump_preferred_and_mcp_policy_when_decomp_on() {
        let project = sample_project();
        let fn_ = sample_fn();
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join(format!("0x{:08x}.c", fn_.addr));
        std::fs::write(
            &path,
            "/* HEXRAYS SCAFFOLD */\nint hx(void) { return 1; }\n",
        )
        .unwrap();
        let opts = PromptOptions {
            include_ghidra_draft: true,
            hexrays_dir: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text = build_builtin_prompt(&project, &[(fn_.clone(), None)], &opts);
        assert!(is_hexrays_scaffold_text(
            "/* HEXRAYS SCAFFOLD */\nint hx(void) { return 1; }\n"
        ));
        assert!(text.contains("HEX-RAYS DECOMPILER DRAFT"));
        assert!(text.contains("int hx(void)"));
        assert!(text.contains("LIVE HEX-RAYS C"));
        assert!(text.contains("NOT IDA disassembly"));
        assert!(text.contains("force_recompile"));
        assert!(text.contains("Hex-Rays is a helper, not the matcher"));
        assert!(text.contains("idb_list() empty is NORMAL"));
        assert!(text.contains("Stopping after an empty"));
        assert!(text.contains("database=<session id"));
        assert!(text.contains("HEX-RAYS FOR THIS FUNCTION"));
        assert!(text.contains("extracted/arm9_dec.bin"));
        assert!(text.contains("Do NOT write IDA / Hex-Rays / MCP"));
        assert!(text.contains("Results stay tool-silent"));

        let off = PromptOptions {
            include_ghidra_draft: false,
            hexrays_dir: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text_off = build_builtin_prompt(&project, &[(fn_, None)], &off);
        assert!(!text_off.contains("HEX-RAYS DECOMPILER DRAFT"));
        assert!(!text_off.contains("HEX-RAYS FOR THIS FUNCTION"));
        assert!(text_off.contains("Do NOT call"));
        assert!(text_off.contains("decompile (Hex-Rays)"));
    }

    #[test]
    fn overlay_index_and_ida_bin_candidates() {
        assert_eq!(overlay_index("ov001"), Some(1));
        assert_eq!(overlay_index("ov29"), Some(29));
        assert_eq!(overlay_index("overlay9_3"), Some(3));
        assert_eq!(overlay_index("arm9"), None);
        assert!(ida_bin_candidates("arm9").contains(&"extracted/arm9_dec.bin".into()));
        assert!(ida_bin_candidates("ov001").contains(&"extracted/overlay9_001.bin".into()));
        assert!(ida_bin_candidates("ov005").contains(&"extracted/ida/ov005.elf".into()));
        assert!(
            ida_bin_candidates("ov005").contains(&"extracted/dsd/arm9_overlays/ov005.bin".into())
        );
    }

    #[test]
    fn parse_overlay_base_reads_decimal_id() {
        let yaml = "overlays:\n  - id: 5\n    base_address: 34340544\n";
        assert_eq!(parse_overlay_base(yaml, 5), Some(0x020b_fec0));
        assert_eq!(parse_overlay_base(yaml, 1), None);
    }

    #[test]
    fn write_arm_le_elf_is_elf32_arm() {
        let dir = tempfile::tempdir().unwrap();
        let dest = dir.path().join("ov.bin.elf");
        write_arm_le_elf(b"\x00\x00\xa0\xe1", 0x020b_fec0, &dest).unwrap();
        let b = std::fs::read(&dest).unwrap();
        assert_eq!(&b[0..4], b"\x7fELF");
        assert_eq!(b[4], 1);
        assert_eq!(b[5], 1);
        assert_eq!(&b[18..20], &40u16.to_le_bytes());
        assert_eq!(&b[24..28], &0x020b_fec0u32.to_le_bytes());
        assert_eq!(&b[0x1000..0x1004], b"\x00\x00\xa0\xe1");
    }

    #[test]
    fn ida_mcp_block_overlay_elf_and_base() {
        let project = sample_project();
        let mut fn_ = sample_fn();
        fn_.module = "ov005".into();
        fn_.addr = 0x020c_16e4;
        fn_.id = "ov005:0x020c16e4".into();
        let dir = tempfile::tempdir().unwrap();
        let ovdir = dir.path().join("extracted/dsd/arm9_overlays");
        std::fs::create_dir_all(&ovdir).unwrap();
        std::fs::write(
            ovdir.join("overlays.yaml"),
            "overlays:\n  - id: 5\n    base_address: 34340544\n",
        )
        .unwrap();
        std::fs::write(ovdir.join("ov005.bin"), b"\x00\x00\xa0\xe1").unwrap();
        let opts = PromptOptions {
            include_ghidra_draft: true,
            local_repo: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text = build_builtin_prompt(&project, &[(fn_, None)], &opts);
        assert!(text.contains("image_base=0x020bfec0"));
        assert!(text.contains("file_offset=0x1824"));
        assert!(text.contains("idb_open THIS FILE:"));
        assert!(text.contains("ov005.elf"));
        assert!(text.contains("RAW overlay .bin"));
        assert!(dir.path().join("extracted/ida/ov005.elf").is_file());
        assert!(text.contains("WRONG ISA") || text.contains("WRONG processor"));
    }

    #[test]
    fn ida_mcp_block_names_existing_bin() {
        let project = sample_project();
        let fn_ = sample_fn();
        let dir = tempfile::tempdir().unwrap();
        let extracted = dir.path().join("extracted");
        std::fs::create_dir_all(&extracted).unwrap();
        let bin = extracted.join("arm9_dec.bin");
        std::fs::write(&bin, b"\x00").unwrap();
        let opts = PromptOptions {
            include_ghidra_draft: true,
            local_repo: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text = build_builtin_prompt(&project, &[(fn_, None)], &opts);
        assert!(text.contains("idb_open THIS FILE:"));
        assert!(text.contains("arm9_dec.bin"));
        assert!(text.contains("idb_list empty is NORMAL"));
    }

    #[test]
    fn near_miss_draft_omitted_when_disabled() {
        let project = sample_project();
        let fn_ = sample_fn();
        let det = FunctionDetail {
            draft: Some("int near_miss(void) { return 1; }\n".into()),
            draft_div: Some(3),
            ..Default::default()
        };
        let on = PromptOptions::default();
        let text_on = build_builtin_prompt(&project, &[(fn_.clone(), Some(det.clone()))], &on);
        assert!(text_on.contains("NEAR-MISS DRAFT — INCLUDED"));
        assert!(text_on.contains("near_miss"));
        assert!(text_on.contains("DRAFT POLICY"));

        let off = PromptOptions {
            include_near_miss_draft: false,
            ..Default::default()
        };
        let text_off = build_builtin_prompt(&project, &[(fn_, Some(det))], &off);
        assert!(!text_off.contains("NEAR-MISS DRAFT — INCLUDED"));
        assert!(text_off.contains("NEAR-MISS: DO NOT USE"));
        assert!(text_off.contains("YOU MUST NOT USE"));
    }

    #[test]
    fn near_miss_from_local_nearmiss_db() {
        let project = sample_project();
        let fn_ = sample_fn();
        let dir = tempfile::tempdir().unwrap();
        let nm = dir.path().join("nearmiss");
        std::fs::create_dir_all(&nm).unwrap();
        let row = serde_json::json!({
            "module": "arm9",
            "addr": format!("0x{:08x}", fn_.addr),
            "name": fn_.name,
            "divergences": 5,
            "c_source": "int tip_from_db(void) { return 42; }\n",
            "source": "test"
        });
        std::fs::write(nm.join("db.jsonl"), format!("{row}\n")).unwrap();
        let opts = PromptOptions {
            include_near_miss_draft: true,
            local_repo: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        // No details draft — should still pull tip C from nearmiss/db.jsonl.
        let text = build_builtin_prompt(&project, &[(fn_.clone(), None)], &opts);
        assert!(text.contains("NEAR-MISS DRAFT — INCLUDED"));
        assert!(text.contains("nearmiss/db.jsonl"));
        assert!(text.contains("tip_from_db"));
        assert!(text.contains("42"));

        let off = PromptOptions {
            include_near_miss_draft: false,
            local_repo: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text_off = build_builtin_prompt(&project, &[(fn_, None)], &off);
        assert!(!text_off.contains("tip_from_db"));
    }

    #[test]
    fn experimental_prompt_requires_provenance_blocks() {
        let project = sample_project();
        let fn_ = sample_fn();
        let text = build_experimental_prompt(&project, &[(fn_, None)], &PromptOptions::default());
        assert!(text.contains("WHO vs HOW vs ATTEMPT TREE"));
        assert!(text.contains("MATCH_RESULT"));
        assert!(text.contains("matchProvenance"));
        assert!(text.contains("no_progress"));
        assert!(text.contains("func_020009e0"));
        assert!(text.contains("model:"));
        assert!(text.contains("reasoning:"));
        assert!(text.contains("harness:"));
        assert!(text.contains("BEFORE YOU FINISH"));
        assert!(text.contains("improvedNearMiss"));
        assert!(text.contains("sessionScope"));
        assert!(text.contains("batchSize"));
        assert!(text.contains("focused")); // single-fn sample → focused
                                           // Credit uses classic author field, not provenance.by
        assert!(text.contains("author:"));
        assert!(text.contains("YOUR_GITHUB_LOGIN") || text.contains("GitHub"));
        assert!(!text.contains("by: \""));
        assert!(text.contains("byte-for-byte"));
        assert!(text.contains("VERIFY"));
        // Attempt tree identity (stable keys + parent links + base of work).
        assert!(text.contains("attemptId"));
        assert!(text.contains("parentAttemptId"));
        assert!(text.contains("functionId"));
        assert!(text.contains("schemaVersion"));
        assert!(!text.contains("loggedAt"));
        assert!(text.contains("ATTEMPT TREE"));
        assert!(text.contains("STATUS RULES"));
        assert!(text.contains("only after verify"));
        assert!(text.contains("only when") && text.contains("improves"));
        assert!(text.contains("MUST call tools/log_attempt.py"));
        assert!(text.contains("stamp_provenance"));
        assert!(text.contains("previous_attempt"));
        assert!(text.contains("usedNearMissDraft"));
        assert!(text.contains("usedGhidraDraft"));
        // Sample function id is baked into the MATCH_RESULT template.
        assert!(text.contains("arm9:0x20009e0") || text.contains(&sample_fn().id));
        // Default prefill when pickers not set.
        assert!(text.contains("model: \"grok-4.5\""));
        assert!(text.contains("reasoning: \"high\""));
        assert!(text.contains("harness: \"grok-build\""));
    }

    #[test]
    fn experimental_prompt_prefills_selected_provenance() {
        let project = sample_project();
        let fn_ = sample_fn();
        let opts = PromptOptions {
            provenance_model: Some("claude-opus-4.8".into()),
            provenance_reasoning: Some("medium".into()),
            provenance_harness: Some("cursor-agent".into()),
            ..Default::default()
        };
        let text = build_experimental_prompt(&project, &[(fn_, None)], &opts);
        assert!(text.contains("model: \"claude-opus-4.8\""));
        assert!(text.contains("reasoning: \"medium\""));
        assert!(text.contains("harness: \"cursor-agent\""));
        assert!(!text.contains("model: \"grok-4.5\""));
    }

    #[test]
    fn draft_trackers_preflect_prompt_inclusions() {
        let project = sample_project();
        let fn_ = sample_fn();
        let det = FunctionDetail {
            draft: Some("int near_miss(void) { return 1; }\n".into()),
            draft_div: Some(2),
            ..Default::default()
        };
        let dir = tempfile::tempdir().unwrap();
        std::fs::write(
            dir.path().join(format!("0x{:08x}.c", fn_.addr)),
            "/* GHIDRA SCAFFOLD */\nint g(void) { return 0; }\n",
        )
        .unwrap();
        let opts = PromptOptions {
            include_near_miss_draft: true,
            include_ghidra_draft: true,
            ghidra_dir: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text = build_experimental_prompt(&project, &[(fn_, Some(det))], &opts);
        assert!(text.contains("usedNearMissDraft: true"));
        assert!(text.contains("usedGhidraDraft: true"));
        assert!(text.contains("kind: mixed") || text.contains("base:\n    kind: mixed"));
    }

    #[test]
    fn experimental_prompt_prefill_author_from_claims_handle() {
        let project = sample_project();
        let fn_ = sample_fn();
        let opts = PromptOptions {
            claims_session: Some(ClaimsSession {
                token: "t".into(),
                handle: "lunavyqo".into(),
            }),
            ..Default::default()
        };
        let text = build_experimental_prompt(&project, &[(fn_, None)], &opts);
        assert!(text.contains("author: \"lunavyqo\""));
        assert!(!text.contains("YOUR_GITHUB_LOGIN"));
        // method block has no by:
        assert!(!text.contains("\n    by:"));
    }

    #[test]
    fn default_builtin_prompt_includes_provenance_and_attempt_tree() {
        // Experimental tracking is now the stock default body.
        let project = sample_project();
        let fn_ = sample_fn();
        let text = build_builtin_prompt(&project, &[(fn_, None)], &PromptOptions::default());
        assert!(text.contains("MATCH_RESULT"));
        assert!(text.contains("matchProvenance"));
        assert!(text.contains("usedNearMissDraft"));
        assert!(text.contains("usedGhidraDraft"));
        assert!(text.contains("sessionScope"));
        assert!(text.contains("log_attempt"));
        assert!(text.contains("stamp_provenance"));
        assert!(text.contains("WHO vs HOW vs ATTEMPT TREE"));
        assert!(text.contains("DRAFT POLICY"));
        assert!(!text.contains("EXPERIMENTAL —"));
    }

    #[test]
    fn default_prompt_requires_claims_md_and_permuter_shutdown() {
        // Always present even without a claims session (models skip soft hints).
        let project = sample_project();
        let fn_ = sample_fn();
        let text = build_builtin_prompt(&project, &[(fn_, None)], &PromptOptions::default());
        assert!(text.contains("REQUIRED — CLAIMS"));
        assert!(text.contains("CLAIMS.md"));
        assert!(text.contains("BEFORE matching"));
        assert!(text.contains("MUST be exactly"));
        assert!(text.contains("Do NOT write"));
        assert!(text.contains("(Grok)"));
        assert!(text.contains("Do NOT unclaim") || text.contains("do NOT unclaim"));
        assert!(text.contains("BYTE-IDENTICAL MATCH"));
        assert!(text.contains("REQUIRED — PERMUTER"));
        assert!(
            text.contains("PROCESS TREE")
                || text.contains("process tree")
                || text.contains("process group")
        );
        assert!(text.contains("taskkill") || text.contains("pkill"));
        // Without session, must not invent a fake API key line.
        assert!(!text.contains("CLAIMS API KEY"));
    }

    #[test]
    fn default_prompt_includes_api_when_session_present() {
        let mut project = sample_project();
        project.claims_api = Some("https://tangos.dev/api/claims".into());
        let fn_ = sample_fn();
        let opts = PromptOptions {
            claims_session: Some(ClaimsSession {
                token: "test-key".into(),
                handle: "tester".into(),
            }),
            ..Default::default()
        };
        let text = build_builtin_prompt(&project, &[(fn_, None)], &opts);
        assert!(text.contains("CLAIMS.md"));
        assert!(text.contains("CLAIMS API KEY"));
        assert!(text.contains("test-key"));
        assert!(text.contains("try-lock"));
        assert!(text.contains("API lock does NOT replace CLAIMS.md"));
        assert!(text.contains("REQUIRED — PERMUTER"));
    }

    #[test]
    fn experimental_prompt_batch_scope_when_multiple_functions() {
        let project = sample_project();
        let a = sample_fn();
        let mut b = sample_fn();
        b.name = "func_other".into();
        b.id = "arm9:0x20009e1".into();
        let text =
            build_experimental_prompt(&project, &[(a, None), (b, None)], &PromptOptions::default());
        assert!(text.contains("sessionScope: batch"));
        assert!(text.contains("batchSize: 2"));
        assert!(text.contains("sessionScope = batch"));
    }

    #[test]
    fn stock_prompt_keeps_match_task_shape_plus_provenance() {
        let project = sample_project();
        let fn_ = sample_fn();
        let det = FunctionDetail {
            disasm: Some(vec![
                "  020009e0:  ldr      r0, [pc, #0x6c]".into(),
                "  020009e4:  ldr      r1, [r0]".into(),
            ]),
            draft: Some("int f(void) { return 0; }\n".into()),
            draft_div: Some(2),
            ..Default::default()
        };
        let text = build_prompt(&project, &[(fn_, Some(det))], &PromptOptions::default());

        // Match-task core
        assert!(text.contains("Match one demo function to the retail binary, byte-for-byte."));
        assert!(text.contains(
            "FUNCTION: func_020009e0   module: arm9   addr: 0x20009e0   size: 120 bytes"
        ));
        assert!(text.contains("NEAR-MISS DRAFT — INCLUDED BELOW"));
        assert!(text.contains("DRAFT POLICY"));
        assert!(text.contains("TARGET DISASSEMBLY (annotated, callees resolved):"));
        assert!(text.contains("Rules: no ROM"));
        assert!(text.contains("Matched means byte-identical"));
        assert!(text.contains("PR POLICY"));
        assert!(text.contains("gh pr create --draft"));
        assert!(text.contains("do NOT open another match draft"));
        assert!(text.contains("do NOT open another progress draft"));
        assert!(text.contains("Reuse is DRAFT-ONLY"));
        assert!(text.contains("Never add to a ready PR"));
        assert!(text.contains("Title MUST start with `match:`"));
        assert!(text.contains("Title MUST start with `wip:`"));
        assert!(text.contains("Pull the latest changes, review, and work from there"));
        assert!(text.contains("Assume all local files are stale"));
        // Provenance / attempt tree (now stock default)
        assert!(text.contains("MATCH_RESULT"));
        assert!(text.contains("matchProvenance"));
        assert!(text.contains("WHO vs HOW vs ATTEMPT TREE"));
        assert!(text.contains("BEFORE YOU FINISH"));
    }

    #[test]
    fn multi_function_header_wording() {
        let project = sample_project();
        let a = sample_fn();
        let mut b = sample_fn();
        b.name = "func_b".into();
        b.id = "arm9:0x2".into();
        let text = build_prompt(&project, &[(a, None), (b, None)], &PromptOptions::default());
        assert!(text.starts_with("Match 2 demo functions to the retail binary, byte-for-byte."));
        assert!(text.contains(
            "Matched means byte-identical - iterate until the verify command reports a MATCH for each function, one at a time (verify before moving on)."
        ));
    }

    #[test]
    fn quick_addition_appended_at_end_without_new_template() {
        let project = sample_project();
        let opts = PromptOptions {
            quick_addition: Some("  Prefer 2004/b56; skip 1.2 unless sweeping.  ".into()),
            ..Default::default()
        };
        let text = build_prompt(&project, &[(sample_fn(), None)], &opts);
        assert!(text.contains("QUICK ADDITION"));
        assert!(text.contains("Prefer 2004/b56; skip 1.2 unless sweeping."));
        assert!(
            text.trim_end()
                .ends_with("Prefer 2004/b56; skip 1.2 unless sweeping."),
            "quick addition must be the last non-empty content"
        );
        // Stock body still present — append only, not a replacement template.
        assert!(text.contains("Match one demo function"));
        assert!(text.contains("MATCH_RESULT"));
    }

    #[test]
    fn quick_addition_empty_is_noop() {
        let project = sample_project();
        let opts = PromptOptions {
            quick_addition: Some("   \n  ".into()),
            ..Default::default()
        };
        let text = build_prompt(&project, &[(sample_fn(), None)], &opts);
        assert!(!text.contains("QUICK ADDITION"));
    }

    #[test]
    fn local_chaosviewer_config_overrides_stale_atlas_compiler() {
        let dir = tempfile::tempdir().unwrap();
        let tools = dir.path().join("tools");
        std::fs::create_dir_all(&tools).unwrap();
        // Stale atlas still on an old pin; local decomp config is current.
        let mut project = sample_project();
        project.compiler = Some("mwccarm 1.2/sp2p3. Flags (C): -O4,p".into());
        project.verify_command = Some(
            "python tools/match.py --c yourfile.c --func {name} --addr 0x{addrHex} \
--size 0x{sizeHex} --module {module} --version 1.2/sp2p3"
                .into(),
        );
        std::fs::write(
            tools.join("chaosviewer.config.json"),
            r#"{
  "name": "demo",
  "github": "https://github.com/you/demo",
  "compiler": "mwccarm 2004/b56. Flags (C): -O4,p -enum int -lang c99 -char signed -interworking -proc arm946e -gccext,on -msgstyle gcc",
  "verifyCommand": "python tools/match.py --c yourfile.c --func {name} --addr 0x{addrHex} --size 0x{sizeHex} --module {module} --version 2004/b56"
}
"#,
        )
        .unwrap();
        let opts = PromptOptions {
            local_repo: Some(dir.path().to_path_buf()),
            ..Default::default()
        };
        let text = build_prompt(&project, &[(sample_fn(), None)], &opts);
        assert!(
            text.contains("COMPILER: mwccarm 2004/b56"),
            "local config must win over atlas compiler"
        );
        assert!(
            !text.contains("COMPILER: mwccarm 1.2/sp2p3"),
            "stale atlas pin must not appear"
        );
        assert!(
            text.contains("--version 2004/b56"),
            "verify command must use local pin"
        );
        assert!(
            !text.contains("--version 1.2/sp2p3"),
            "stale verify version must not appear"
        );
    }
}
