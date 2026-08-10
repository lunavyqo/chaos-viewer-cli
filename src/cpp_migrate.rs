//! Built-in prompt for C++ language-mode migration / readable remakes.
//!
//! sm64ds docs (authoritative):
//! - `notes/runbook-type-reconstruction.md` — ladder, safety model, procedure
//! - `notes/plan-cpp-language-mode.md` — phased backlog (Phase 1 = SDK namespaces)
//!
//! Goal: idiomatic, readable C++ that still **byte-matches** the retail ROM.
//! This is **not** matching from scratch — the function is already matched;
//! we rewrite description (real methods / namespaces) without changing bytes.

use std::path::Path;

use crate::langmode::{read_src, symbol_from_src_path};
use crate::prompt::PromptOptions;
use crate::schema::{ChaosFunction, FunctionDetail, ProjectConfig};

/// Built-in template id for C++ migrate / cleanup prompts.
pub const CPP_MIGRATE_ID: &str = "chaos-cpp-migrate";
pub const CPP_MIGRATE_NAME: &str = "C++ migrate (runbook · readable · byte-match)";

/// Which plan phase to emphasize in the prompt body.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum CppMigratePhase {
    /// Phase 1 — layout-free SDK namespaces (`langmode_audit --list layout-free`).
    #[default]
    Phase1SdkNamespaces,
    /// General: follow runbook; pick any unmigrated class/method.
    General,
}

impl CppMigratePhase {
    pub fn label(self) -> &'static str {
        match self {
            Self::Phase1SdkNamespaces => "Phase 1 — SDK namespaces (layout-free)",
            Self::General => "General — runbook-driven class slice",
        }
    }

    pub fn as_str(self) -> &'static str {
        match self {
            Self::Phase1SdkNamespaces => "phase1",
            Self::General => "general",
        }
    }

    pub fn parse(s: &str) -> Option<Self> {
        match s.to_ascii_lowercase().as_str() {
            "1" | "phase1" | "phase-1" | "sdk" | "layout-free" | "layoutfree" => {
                Some(Self::Phase1SdkNamespaces)
            }
            "general" | "any" | "0" | "all" => Some(Self::General),
            _ => None,
        }
    }
}

/// Build the stock C++ migration prompt for one or more atlas functions.
pub fn build_cpp_migrate_prompt(
    project: &ProjectConfig,
    functions: &[(ChaosFunction, Option<FunctionDetail>)],
    opts: &PromptOptions,
) -> String {
    let project = ProjectConfig::resolve_for_prompt(project, opts.local_repo.as_deref());
    let phase = opts.cpp_migrate_phase.unwrap_or_default();
    let n = if functions.is_empty() {
        1
    } else {
        functions.len()
    };
    let name = if project.name.is_empty() {
        "decomp"
    } else {
        project.name.as_str()
    };

    let mut parts = Vec::new();
    parts.push(header(name, n, phase, opts));
    for (fn_, det) in functions {
        parts.push(function_section(&project, fn_, det.as_ref(), opts));
    }
    parts.push(footer(&project, n, phase, opts));
    parts.join("\n\n")
}

fn header(name: &str, n: usize, phase: CppMigratePhase, opts: &PromptOptions) -> String {
    let task = if n == 1 {
        format!("Migrate one already-matched {name} function to idiomatic readable C++.")
    } else {
        format!("Migrate {n} already-matched {name} functions to idiomatic readable C++.")
    };

    let mut lines = vec![
        task,
        String::new(),
        "======================================================================".into(),
        "TASK — C++ LANGUAGE-MODE / READABLE REMAKE (NOT fresh matching)".into(),
        "======================================================================".into(),
        "The bytes are already correct (or nearly). The source *description* is wrong:".into(),
        "hand-spelled mangled symbols, `int *self`, flat C for C++ names. Your job:".into(),
        "rewrite to **real C++** the compiler mangles for you, while **keeping".into(),
        "byte-identical** output under the project's pinned mwccarm.".into(),
        String::new(),
        "Discord / maintainer guidance (do all of this):".into(),
        "  1. **Review the runbook** before editing.".into(),
        "  2. Write **idiomatic, readable C++** that still **byte-matches** the retail ROM.".into(),
        "  3. Prefer **Phase 1** work when starting (smallest blast radius).".into(),
        String::new(),
        "======================================================================".into(),
        "REQUIRED READING (in the decomp checkout — open these files)".into(),
        "======================================================================".into(),
        "  • notes/runbook-type-reconstruction.md".into(),
        "      Ladder (rung 0→3), safety model (offset/name/type), procedure, dead ends.".into(),
        "  • notes/plan-cpp-language-mode.md".into(),
        "      Phased backlog. Phase 0 done. Phase 1 = SDK namespaces (layout-free).".into(),
        "  • notes/cpp-naming-guide.md  (mangling / naming conventions)".into(),
        "  • CONTRIBUTING.md / notes/rom-build.md  (toolchain + ROM setup if cold)".into(),
        String::new(),
        format!("ACTIVE PHASE EMPHASIS: {}", phase.label()),
    ];

    match phase {
        CppMigratePhase::Phase1SdkNamespaces => {
            lines.push(String::new());
            lines.push("PHASE 1 — what it is (plan-cpp-language-mode.md § Phase 1)".into());
            lines.push(
                "  • Population: mangled prefixes with **no** include/<Name>.h **and** no\
 ctor/dtor → treated as **namespaces** (not classes)."
                    .into(),
            );
            lines.push(
                "  • `langmode_audit.py` labels these **layout-free**. Do not widen by eye.".into(),
            );
            lines.push(
                "  • Zero layout risk: no `this`, no vtable, no struct, no includers.".into(),
            );
            lines.push("  • Migration shape (body often unchanged):".into());
            lines.push("```cpp".into());
            lines.push("//cpp".into());
            lines.push("// @symbol _ZN2GX10EndLoadTexEv".into());
            lines.push("namespace GX { void EndLoadTex() { /* body unchanged */ } }".into());
            lines.push("```".into());
            lines
                .push("  • Work list: `python3 tools/langmode_audit.py --list layout-free`".into());
            lines.push(
                "  • Goal of Phase 1: prove audit → migrate → byte-verify → re-bank at\
 smallest blast radius (~12% of backlog historically)."
                    .into(),
            );
        }
        CppMigratePhase::General => {
            lines.push(String::new());
            lines.push(
                "GENERAL: class-at-a-time vertical slices (rung 0/2 → 3 with real header).\
 Prefer plain methods before blocked destructor work. See plan § Phase 3 vs 2."
                    .into(),
            );
        }
    }

    lines.push(String::new());
    lines.push("======================================================================".into());
    lines.push("HARD RULES".into());
    lines.push("======================================================================".into());
    lines.push(
        "  • Byte gate is the only verdict. match.py for iteration; build_pin.verify\
 / rombuild + eligible.py bracket for real land."
            .into(),
    );
    lines.push("  • Rename freely; treat every retype as codegen-affecting until measured.".into());
    lines.push("  • A commit may rewrite a file OR move it, never both (attribution).".into());
    lines
        .push("  • Do not invent headers / widen layout-free by eye. Trust langmode_audit.".into());
    lines.push(
        "  • Dead ends (runbook §7): by-value class params; polymorphic dtor as key\
 function — do not force them."
            .into(),
    );
    lines.push("  • Keep `// @symbol <mangled>` so delinks/attribution stay wired.".into());

    if let Some(repo) = opts.local_repo.as_ref() {
        lines.push(String::new());
        lines.push(format!(
            "LOCAL DECOMP: {}  — work only inside this tree.",
            repo.display()
        ));
    }

    lines.join("\n")
}

fn function_section(
    project: &ProjectConfig,
    fn_: &ChaosFunction,
    _det: Option<&FunctionDetail>,
    opts: &PromptOptions,
) -> String {
    let mut lines = vec![
        "=".repeat(70),
        format!(
            "FUNCTION: {}   module: {}   addr: 0x{:x}   size: {} bytes   matched: {}",
            fn_.name, fn_.module, fn_.addr, fn_.size, fn_.matched
        ),
        format!("atlas id: {}", fn_.id),
    ];
    if let Some(src) = fn_.src_path.as_ref() {
        lines.push(format!("src_path (atlas): {src}"));
    }
    if let Some(author) = fn_.author.as_ref() {
        lines.push(format!("matched by: {author}"));
    }

    // Prefer live file under local_repo (src/_Z….c[pp] or atlas path).
    let mut body: Option<String> = None;
    let mut body_label = String::new();
    if let Some(repo) = opts.local_repo.as_ref() {
        let candidates = candidate_src_paths(fn_);
        for rel in &candidates {
            if let Some(text) = read_src(repo, rel) {
                body = Some(text);
                body_label = rel.clone();
                break;
            }
        }
    }
    if let Some(text) = body {
        lines.push(String::new());
        lines.push(format!(
            "CURRENT SOURCE — {body_label}  (rewrite in place toward real C++)"
        ));
        lines.push("```c".into());
        lines.push(text);
        lines.push("```".into());
    } else {
        lines.push(String::new());
        lines.push(
            "CURRENT SOURCE: not found under local_repo. Open the file for this symbol\
 (usually src/<mangled>.c or .cpp) and attach it yourself."
                .into(),
        );
    }

    if let Some(cmd) = &project.verify_command {
        lines.push(String::new());
        lines.push("VERIFY after every rewrite (must still MATCH):".into());
        lines.push(format!(
            "  {}",
            crate::prompt::fill_template(cmd, project, fn_)
        ));
    } else {
        lines.push(String::new());
        lines.push("VERIFY:".into());
        lines.push(format!(
            "  python tools/match.py --c <yourfile> --func {} --addr 0x{:x} --size 0x{:x} --module {} --version 2004/b56",
            fn_.name, fn_.addr, fn_.size, fn_.module
        ));
    }
    lines.push(
        "Then: build_pin.verify for the pin the build honours; eligible.py bracket if\
 you touched a shared header (Phase 1 usually does not)."
            .into(),
    );

    lines.push(String::new());
    lines.push("TARGET SHAPE (Phase 1 / namespace exemplar — adapt names):".into());
    lines.push("```cpp".into());
    lines.push("//cpp".into());
    lines.push(format!("// @symbol {}", fn_.name));
    lines.push("// Prefer: namespace Ns { void Fn(...) { ... } }  or  Class::Method()".into());
    lines.push(
        "// so mwccarm mangles the symbol — do NOT hand-spell _ZN… in the definition.".into(),
    );
    lines.push("```".into());

    lines.join("\n")
}

fn candidate_src_paths(fn_: &ChaosFunction) -> Vec<String> {
    let mut v = Vec::new();
    if let Some(p) = fn_.src_path.as_ref() {
        v.push(p.clone());
        // strip leading src/ duplicates handled by join
    }
    let stem = fn_.name.as_str();
    if stem.starts_with("_Z") {
        v.push(format!("src/{stem}.c"));
        v.push(format!("src/{stem}.cpp"));
    }
    if let Some(sym) = symbol_from_src_path(fn_.src_path.as_deref().unwrap_or("")) {
        v.push(format!("src/{sym}.c"));
        v.push(format!("src/{sym}.cpp"));
    }
    v
}

fn footer(
    project: &ProjectConfig,
    n: usize,
    phase: CppMigratePhase,
    opts: &PromptOptions,
) -> String {
    let each = if n > 1 {
        "each function"
    } else {
        "the function"
    };
    let mut lines = vec![
        "======================================================================".into(),
        "PROCEDURE (from the runbook — abbreviated)".into(),
        "======================================================================".into(),
        format!("1. Confirm scope: {each} is on the Phase list (`langmode_audit.py`)."),
        "2. Read the runbook ladder (rung 2 unmigrated → rung 3 migrated).".into(),
        "3. Rewrite the TU: real namespace/class method; keep // @symbol; //cpp first line if needed."
            .into(),
        "4. Byte-verify until MATCH under the pin (2004/b56 for sm64ds).".into(),
        "5. Do not leave hand-spelled _ZN… definitions if the compiler can mangle them.".into(),
        "6. PR: note compiler version + address; one logical migration slice.".into(),
        String::new(),
        format!("Phase emphasis remains: {}.", phase.label()),
        String::new(),
        "Pull latest, review remote tip, work from there. Assume local files may be stale."
            .into(),
    ];
    if let Some(rules) = &project.rules {
        lines.push(String::new());
        lines.push(format!("Rules: {rules}"));
    }
    if opts.claims_session.is_some() || project.claims_api.is_some() {
        lines.push(String::new());
        lines.push(
            "Claims: for multi-person work still coordinate via CLAIMS.md / claims API\
 if you touch ranges others own — migration is usually same-author cleanup."
                .into(),
        );
    }
    lines.push(String::new());
    lines.push("Refuse to claim \"done\" without verify MATCH (byte-identical).".into());
    lines.join("\n")
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::schema::ChaosFunction;

    fn sample_fn() -> ChaosFunction {
        ChaosFunction {
            id: "arm9:0x2000000".into(),
            module: "arm9".into(),
            name: "_ZN4cstd6strlenEPKc".into(),
            addr: 0x0200_0000,
            size: 0x20,
            matched: true,
            src_path: Some("src/_ZN4cstd6strlenEPKc.c".into()),
            author: Some("you".into()),
            div: None,
            cat: None,
            floor: None,
            sim: None,
            sibling: None,
            match_provenance: None,
        }
    }

    #[test]
    fn cpp_migrate_prompt_mentions_runbook_and_phase1() {
        let project = ProjectConfig {
            name: "sm64ds-decomp".into(),
            github: "https://github.com/tangosdev/sm64ds-decomp".into(),
            verify_command: Some(
                "python tools/match.py --func {name} --addr 0x{addrHex} --size 0x{sizeHex} --module {module} --version 2004/b56"
                    .into(),
            ),
            ..Default::default()
        };
        let opts = PromptOptions {
            cpp_migrate_phase: Some(CppMigratePhase::Phase1SdkNamespaces),
            ..Default::default()
        };
        let text = build_cpp_migrate_prompt(&project, &[(sample_fn(), None)], &opts);
        assert!(text.contains("runbook-type-reconstruction.md"));
        assert!(text.contains("plan-cpp-language-mode.md"));
        assert!(text.contains("PHASE 1"));
        assert!(text.contains("layout-free"));
        assert!(text.contains("idiomatic"));
        assert!(
            text.contains("byte-match")
                || text.contains("byte-identical")
                || text.contains("byte-matches")
        );
        assert!(text.contains("_ZN4cstd6strlenEPKc"));
        assert!(text.contains("namespace GX"));
        assert!(text.contains("2004/b56"));
    }
}
