//! Priority ranking for **Match** mode (web viewer rules).
//!
//! C++ migrate is a separate [`crate::tui`] **work mode**, not a fifth priority
//! list mixed with Nearly / Scaffolded / Biggest / Smallest.

use std::collections::{HashMap, HashSet};

use crate::schema::ChaosFunction;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PriorityMode {
    Nearly,
    Scaffolded,
    Biggest,
    Smallest,
}

impl PriorityMode {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Nearly => "nearly",
            Self::Scaffolded => "scaffolded",
            Self::Biggest => "biggest",
            Self::Smallest => "smallest",
        }
    }

    pub fn parse(s: &str) -> Option<Self> {
        match s.to_ascii_lowercase().as_str() {
            "nearly" | "near" | "near-miss" => Some(Self::Nearly),
            "scaffolded" | "scaffold" | "sim" => Some(Self::Scaffolded),
            "biggest" | "bytes" | "size" => Some(Self::Biggest),
            "smallest" | "small" | "tiny" => Some(Self::Smallest),
            _ => None,
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Nearly => "Nearly done",
            Self::Scaffolded => "Best scaffolded",
            Self::Biggest => "Biggest bytes",
            Self::Smallest => "Smallest functions",
        }
    }

    pub fn cycle(self) -> Self {
        match self {
            Self::Nearly => Self::Scaffolded,
            Self::Scaffolded => Self::Biggest,
            Self::Biggest => Self::Smallest,
            Self::Smallest => Self::Nearly,
        }
    }
}

/// Sort for the C++ migrate worklist (Priorities page in CppMigrate mode only).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum CppMigrateSort {
    #[default]
    Name,
    SizeAsc,
    SizeDesc,
}

impl CppMigrateSort {
    pub fn cycle(self) -> Self {
        match self {
            Self::Name => Self::SizeAsc,
            Self::SizeAsc => Self::SizeDesc,
            Self::SizeDesc => Self::Name,
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Name => "name a–z",
            Self::SizeAsc => "smallest first",
            Self::SizeDesc => "biggest first",
        }
    }
}

const TOP_N: usize = 25;

/// Rank unmatched, unclaimed functions for Match-mode priorities.
pub fn priority_rows<'a>(
    functions: &'a [ChaosFunction],
    locked_by: &HashMap<String, String>,
    mode: PriorityMode,
) -> Vec<&'a ChaosFunction> {
    let mut un: Vec<&ChaosFunction> = functions
        .iter()
        .filter(|f| !f.matched && !locked_by.contains_key(&f.id))
        .collect();

    match mode {
        PriorityMode::Nearly => {
            un.retain(|f| {
                f.div.is_some() && !f.cat.as_deref().unwrap_or("").contains("materialization")
            });
            un.sort_by(|a, b| {
                a.div
                    .cmp(&b.div)
                    .then_with(|| a.size.cmp(&b.size))
                    .then_with(|| a.name.cmp(&b.name))
            });
        }
        PriorityMode::Scaffolded => {
            un.retain(|f| f.sim.is_some() && f.floor.is_none());
            un.sort_by(|a, b| {
                b.sim
                    .partial_cmp(&a.sim)
                    .unwrap_or(std::cmp::Ordering::Equal)
                    .then_with(|| a.name.cmp(&b.name))
            });
        }
        PriorityMode::Biggest => {
            un.retain(|f| f.floor.is_none());
            un.sort_by(|a, b| b.size.cmp(&a.size).then_with(|| a.name.cmp(&b.name)));
        }
        PriorityMode::Smallest => {
            un.retain(|f| f.floor.is_none());
            un.sort_by(|a, b| a.size.cmp(&b.size).then_with(|| a.name.cmp(&b.name)));
        }
    }

    un.into_iter().take(TOP_N).collect()
}

/// Whether an atlas row is a layout-free (Phase 1) candidate.
pub fn is_layout_free_fn(f: &ChaosFunction, layout_free_symbols: &HashSet<String>) -> bool {
    if layout_free_symbols.is_empty() {
        return false;
    }
    if layout_free_symbols.contains(&f.name) {
        return true;
    }
    if let Some(src) = f.src_path.as_deref() {
        if let Some(stem) = std::path::Path::new(src)
            .file_stem()
            .and_then(|s| s.to_str())
        {
            return layout_free_symbols.contains(stem);
        }
    }
    false
}

/// C++ migrate Phase 1 worklist from a layout-free symbol set.
///
/// Includes **matched** functions (migration, not fresh matching). Not capped
/// like Match priorities — Phase 1 lists are small.
pub fn cpp_migrate_rows<'a>(
    functions: &'a [ChaosFunction],
    locked_by: &HashMap<String, String>,
    layout_free_symbols: &HashSet<String>,
    sort: CppMigrateSort,
) -> Vec<&'a ChaosFunction> {
    if layout_free_symbols.is_empty() {
        return Vec::new();
    }
    let mut rows: Vec<&ChaosFunction> = functions
        .iter()
        .filter(|f| !locked_by.contains_key(&f.id))
        .filter(|f| is_layout_free_fn(f, layout_free_symbols))
        .collect();
    match sort {
        CppMigrateSort::Name => {
            rows.sort_by(|a, b| a.name.cmp(&b.name).then_with(|| a.size.cmp(&b.size)));
        }
        CppMigrateSort::SizeAsc => {
            rows.sort_by(|a, b| a.size.cmp(&b.size).then_with(|| a.name.cmp(&b.name)));
        }
        CppMigrateSort::SizeDesc => {
            rows.sort_by(|a, b| b.size.cmp(&a.size).then_with(|| a.name.cmp(&b.name)));
        }
    }
    rows
}

/// Alias kept for CLI / docs that still say “phase1 rows”.
pub fn priority_rows_cpp_phase1<'a>(
    functions: &'a [ChaosFunction],
    locked_by: &HashMap<String, String>,
    layout_free_symbols: &HashSet<String>,
) -> Vec<&'a ChaosFunction> {
    cpp_migrate_rows(
        functions,
        locked_by,
        layout_free_symbols,
        CppMigrateSort::Name,
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fn_(
        id: &str,
        matched: bool,
        size: u64,
        div: Option<u64>,
        sim: Option<f64>,
        floor: Option<&str>,
        cat: Option<&str>,
    ) -> ChaosFunction {
        ChaosFunction {
            id: id.into(),
            module: "arm9".into(),
            name: id.into(),
            addr: 0x2000000,
            size,
            matched,
            src_path: None,
            author: None,
            div,
            cat: cat.map(str::to_string),
            floor: floor.map(str::to_string),
            sim,
            sibling: None,
            match_provenance: None,
        }
    }

    #[test]
    fn nearly_sorts_by_div_then_size() {
        let fns = vec![
            fn_("a", false, 100, Some(3), None, None, None),
            fn_("b", false, 50, Some(1), None, None, None),
            fn_("c", false, 10, Some(1), None, None, None),
            fn_("d", true, 10, Some(0), None, None, None),
            fn_(
                "e",
                false,
                5,
                Some(1),
                None,
                None,
                Some("materialization leak"),
            ),
        ];
        let locked = HashMap::new();
        let rows = priority_rows(&fns, &locked, PriorityMode::Nearly);
        assert_eq!(
            rows.iter().map(|f| f.id.as_str()).collect::<Vec<_>>(),
            vec!["c", "b", "a"]
        );
    }

    #[test]
    fn biggest_excludes_floor_and_claimed() {
        let fns = vec![
            fn_("big", false, 1000, None, None, None, None),
            fn_("floor", false, 2000, None, None, Some("parked"), None),
            fn_("mid", false, 500, None, None, None, None),
        ];
        let mut locked = HashMap::new();
        locked.insert("big".into(), "alice".into());
        let rows = priority_rows(&fns, &locked, PriorityMode::Biggest);
        assert_eq!(rows.len(), 1);
        assert_eq!(rows[0].id, "mid");
    }

    #[test]
    fn smallest_sorts_by_size_asc_excludes_floor_matched_claimed() {
        let fns = vec![
            fn_("tiny", false, 4, None, None, None, None),
            fn_("mid", false, 50, None, None, None, None),
            fn_("huge", false, 9000, None, None, None, None),
            fn_("floor", false, 2, None, None, Some("parked"), None),
            fn_("matched", true, 1, None, None, None, None),
            fn_("claimed", false, 3, None, None, None, None),
        ];
        let mut locked = HashMap::new();
        locked.insert("claimed".into(), "bob".into());
        let rows = priority_rows(&fns, &locked, PriorityMode::Smallest);
        assert_eq!(
            rows.iter().map(|f| f.id.as_str()).collect::<Vec<_>>(),
            vec!["tiny", "mid", "huge"]
        );
    }

    #[test]
    fn match_priority_cycle_has_no_cpp_mode() {
        let mut m = PriorityMode::Nearly;
        let mut seen = vec![m];
        for _ in 0..4 {
            m = m.cycle();
            seen.push(m);
        }
        assert!(seen.iter().all(|x| {
            matches!(
                x,
                PriorityMode::Nearly
                    | PriorityMode::Scaffolded
                    | PriorityMode::Biggest
                    | PriorityMode::Smallest
            )
        }));
        assert_eq!(m, PriorityMode::Nearly); // period 4
        assert_eq!(seen.len(), 5);
    }

    #[test]
    fn cpp_migrate_rows_include_matched_layout_free() {
        let mut a = fn_("_ZN4cstd6strlenEPKc", true, 20, None, None, None, None);
        a.name = "_ZN4cstd6strlenEPKc".into();
        let mut b = fn_("unrelated", true, 10, None, None, None, None);
        b.name = "func_other".into();
        let mut syms = HashSet::new();
        syms.insert("_ZN4cstd6strlenEPKc".into());
        let fns = [a, b];
        let rows = cpp_migrate_rows(&fns, &HashMap::new(), &syms, CppMigrateSort::Name);
        assert_eq!(rows.len(), 1);
        assert_eq!(rows[0].name, "_ZN4cstd6strlenEPKc");
    }
}
