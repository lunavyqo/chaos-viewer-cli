//! Priority ranking (matches web viewer rules).

use std::collections::{HashMap, HashSet};

use crate::schema::ChaosFunction;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PriorityMode {
    Nearly,
    Scaffolded,
    Biggest,
    Smallest,
    /// C++ migrate Phase 1: layout-free SDK namespaces (`langmode_audit --list layout-free`).
    CppPhase1,
}

impl PriorityMode {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Nearly => "nearly",
            Self::Scaffolded => "scaffolded",
            Self::Biggest => "biggest",
            Self::Smallest => "smallest",
            Self::CppPhase1 => "cpp-phase1",
        }
    }

    pub fn parse(s: &str) -> Option<Self> {
        match s.to_ascii_lowercase().as_str() {
            "nearly" | "near" | "near-miss" => Some(Self::Nearly),
            "scaffolded" | "scaffold" | "sim" => Some(Self::Scaffolded),
            "biggest" | "bytes" | "size" => Some(Self::Biggest),
            "smallest" | "small" | "tiny" => Some(Self::Smallest),
            "cpp-phase1" | "phase1" | "layout-free" | "cpp1" | "sdk" => Some(Self::CppPhase1),
            _ => None,
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Nearly => "Nearly done",
            Self::Scaffolded => "Best scaffolded",
            Self::Biggest => "Biggest bytes",
            Self::Smallest => "Smallest functions",
            Self::CppPhase1 => "C++ Phase 1 (layout-free)",
        }
    }

    pub fn cycle(self) -> Self {
        match self {
            Self::Nearly => Self::Scaffolded,
            Self::Scaffolded => Self::Biggest,
            Self::Biggest => Self::Smallest,
            Self::Smallest => Self::CppPhase1,
            Self::CppPhase1 => Self::Nearly,
        }
    }
}

const TOP_N: usize = 25;

/// Rank unmatched, unclaimed functions for the given mode.
///
/// For [`PriorityMode::CppPhase1`], prefer [`priority_rows_cpp_phase1`] with a
/// symbol set from `langmode_audit.py --list layout-free` (matched functions).
pub fn priority_rows<'a>(
    functions: &'a [ChaosFunction],
    locked_by: &HashMap<String, String>,
    mode: PriorityMode,
) -> Vec<&'a ChaosFunction> {
    if mode == PriorityMode::CppPhase1 {
        // Without a layout-free set, fall back to empty — caller should use
        // priority_rows_cpp_phase1 after loading langmode data.
        return Vec::new();
    }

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
            // Same filters as Biggest: open work only, no floor parking.
            // Whole-repo ranking by size ascending (quick wins / easy targets).
            un.retain(|f| f.floor.is_none());
            un.sort_by(|a, b| a.size.cmp(&b.size).then_with(|| a.name.cmp(&b.name)));
        }
        PriorityMode::CppPhase1 => unreachable!("handled above"),
    }

    un.into_iter().take(TOP_N).collect()
}

/// Phase 1 C++ migrate targets: atlas rows whose name / src stem is layout-free.
///
/// Includes **matched** functions (migration work, not fresh matching).
pub fn priority_rows_cpp_phase1<'a>(
    functions: &'a [ChaosFunction],
    locked_by: &HashMap<String, String>,
    layout_free_symbols: &HashSet<String>,
) -> Vec<&'a ChaosFunction> {
    if layout_free_symbols.is_empty() {
        return Vec::new();
    }
    let mut rows: Vec<&ChaosFunction> = functions
        .iter()
        .filter(|f| !locked_by.contains_key(&f.id))
        .filter(|f| {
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
        })
        .collect();
    rows.sort_by(|a, b| a.name.cmp(&b.name).then_with(|| a.size.cmp(&b.size)));
    rows.into_iter().take(TOP_N).collect()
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
}
