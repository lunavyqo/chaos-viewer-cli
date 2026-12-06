#include "chaos/tools.hpp"

namespace chaos {
namespace {

const std::vector<ToolCard>& catalog() {
    static const std::vector<ToolCard> cards = {
        {"unpack.py", ToolCategory::Core, "Extract module binaries from a local ROM.", "Writes arm9.bin / arm7.bin (and overlays) for match + disasm.", "tools/unpack.py", nullptr},
        {"disasm.py", ToolCategory::Core, "Disassemble a binary range (inspect / debug).", "Stdout assembly only — does not write ledgers or src.", "tools/disasm.py", nullptr},
        {"match.py", ToolCategory::Core, "Compile candidate C and byte-compare to target (verify).", "Judge for matches: match / near_miss / error scores. No bank by itself.", "tools/match.py", nullptr},
        {"bank.py", ToolCategory::Core, "Promote a verified match (src + credit). NOT a new try.", "Final ledger / src promote. May stamp how (EP) or only fan-out verify (SM64DS) — use stamp_provenance when bank does not stamp how.", "tools/bank.py", nullptr},
        {"progress.py", ToolCategory::Core, "Report matched % vs function universe.", "Read-only report (optional README progress bar rewrite).", "tools/progress.py", nullptr},
        {"log_attempt.py", ToolCategory::Experimental, "REQUIRED after every try: append attempt-tree node (any status).", "Appends config/match_attempts.jsonl. matched only after verify; near_miss when tip improves; else no_progress. No wall-clock times.", "tools/log_attempt.py", nullptr},
        {"stamp_provenance.py", ToolCategory::Experimental, "On MATCH: stamp final how (model / reasoning / harness).", "Writes match_provenance.jsonl how-row. NOT a new try; does not replace log_attempt. Prefer when bank is fan-out only.", "tools/stamp_provenance.py", nullptr},
        {"match_attempts.py", ToolCategory::Experimental, "Library: attempt-tree schema, ids, draft-flag inheritance.", "I/O helpers for the attempt jsonl — used by log_attempt.", "tools/match_attempts.py", nullptr},
        {"match_provenance.py", ToolCategory::Experimental, "Library: final how-ledger (model / reasoning / harness).", "Reads/writes match_provenance.jsonl for banked matches.", "tools/match_provenance.py", nullptr},
        {"chaos_db_ci.py", ToolCategory::Atlas, "CI-safe atlas rebuild from committed data (no ROM).", "Writes chaos-db.json (matched flags, stats, provenance on funcs).", "tools/chaos_db_ci.py", nullptr},
        {"generate_details.py", ToolCategory::Atlas, "Build per-module detail chunks (disasm text ± drafts).", "Writes details/<module>.json for viewer lazy load.", "tools/generate_details.py", nullptr},
        {"generate-chaos-db.py", ToolCategory::Atlas, "Full atlas generator (often in web tree or decomp scripts).", "chaos-db.json + details — may use bins and local tools.", "scripts/generate-chaos-db.py", "tools/generate-chaos-db.py"},
        {"chaosviewer.config.json", ToolCategory::Atlas, "Project blurb for prompts (github, rules, verify_command).", "Feeds atlas project block / Lagoon prompt project text.", "tools/chaosviewer.config.json", "chaosviewer.config.json"},
        {"pr_validate.py", ToolCategory::Optional, "PR / CI hygiene checks for the decomp.", "Exit status only — no progress ledgers.", "tools/pr_validate.py", nullptr},
        {"claims.py", ToolCategory::Coordination, "Lock coordination client for multi-person matching.", "Remote claims API (+ optional CLAIMS.md); not match status.", "tools/claims.py", nullptr},
        {"langmode_audit.py", ToolCategory::Core, "C/C++ language-mode gap audit (Phase 1 layout-free list).", "Reports only — --list layout-free / --check ratchet; no src rewrite.", "tools/langmode_audit.py", nullptr},
        {"gen_header.py", ToolCategory::Core, "Header differential report (observed fields vs include/).", "Writes build/ reports only — does not edit include/.", "tools/gen_header.py", nullptr},
        {"eligible.py", ToolCategory::Core, "Enrollment / byte-gate bracket around header migrations.", "Baseline + after counts; CI-facing eligible list.", "tools/eligible.py", nullptr},
        {"header_cpp_sweep.py", ToolCategory::Optional, "Compile every header as C and C++ (catch dead #ifdef blocks).", "Stdout defects only.", "tools/header_cpp_sweep.py", nullptr},
        {"affected_src.py", ToolCategory::Optional, "List TUs reached by a header (blast radius before retype).", "Stdout paths only.", "tools/affected_src.py", nullptr},
        {"worklist.py", ToolCategory::Automation, "Emit target batch + context for agents / automation.", "Writes worklist JSONL (inputs for swarm/cascade/agents).", "tools/worklist.py", nullptr},
        {"triage.py", ToolCategory::Automation, "Bucket unmatched functions by difficulty / tier.", "Planning output only — does not bank matches.", "tools/triage.py", nullptr},
        {"swarm.py", ToolCategory::Automation, "Zero-token / template matching tier.", "May write candidate C; verify still decides.", "tools/swarm.py", nullptr},
        {"cascade.py", ToolCategory::Automation, "Cheap LLM pass on near-miss / template failures.", "Candidate C via API; optional apply of wins.", "tools/cascade.py", nullptr},
        {"clone.py", ToolCategory::Automation, "Free structural clone matcher (no LLM).", "Banks or proposes clones when structure matches.", "tools/clone.py", nullptr},
        {"coddog.py", ToolCategory::Automation, "Opcode-similarity scheduler for related targets.", "Worklists / ordering — not final match by itself.", "tools/coddog.py", nullptr},
        {"nearmiss_db.py", ToolCategory::Optional, "Persistent best near-miss C store.", "Updates near-miss database / best draft scores.", "tools/nearmiss_db.py", nullptr},
        {"m2c_draft.py", ToolCategory::Optional, "m2c semantic C draft for one function.", "Produces draft C for a human/agent to refine.", "tools/m2c_draft.py", nullptr},
        {"nonmatching.py", ToolCategory::Optional, "NONMATCHING hatch for logic-correct non-byte matches.", "Src markers / decompiled-not-matched accounting.", "tools/nonmatching.py", nullptr},
        {"ghidra_out/", ToolCategory::Optional, "Ghidra decompiler scaffolds (folder, not a .py).", "Approx C dumps; chaos Prompt h may attach them.", "ghidra_out", nullptr},
        {"hexrays_out/", ToolCategory::Optional, "Hex-Rays / IDA dumped C (folder; live MCP is separate).", "Approx C dumps; Prompt h prefers these over ghidra_out.", "hexrays_out", nullptr},
        {"mwccarm/", ToolCategory::Core, "Compiler toolchain used by match/bank (when present).", "Builds objects for byte compare — shared by verify tools.", "tools/mwccarm", "tools/mwccarm/mwccarm.exe"},
    };
    return cards;
}

bool path_exists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) || std::filesystem::is_directory(path, error);
}

}  // namespace

const char* tool_category_label(ToolCategory category) {
    switch (category) {
    case ToolCategory::Core:
        return "core";
    case ToolCategory::Atlas:
        return "atlas";
    case ToolCategory::Experimental:
        return "experimental";
    case ToolCategory::Automation:
        return "automation";
    case ToolCategory::Coordination:
        return "coordination";
    case ToolCategory::Optional:
        return "optional";
    }
    return "core";
}

ToolCategory cycle_tool_category(ToolCategory category) {
    switch (category) {
    case ToolCategory::Core:
        return ToolCategory::Atlas;
    case ToolCategory::Atlas:
        return ToolCategory::Experimental;
    case ToolCategory::Experimental:
        return ToolCategory::Automation;
    case ToolCategory::Automation:
        return ToolCategory::Coordination;
    case ToolCategory::Coordination:
        return ToolCategory::Optional;
    case ToolCategory::Optional:
        return ToolCategory::Core;
    }
    return ToolCategory::Core;
}

const std::vector<ToolCard>& tool_cards() { return catalog(); }

bool tool_present(const std::filesystem::path& repo, const ToolCard& card) { return tool_found_path(repo, card).has_value(); }

std::optional<std::filesystem::path> tool_found_path(const std::filesystem::path& repo, const ToolCard& card) {
    for (const char* relative : {card.detect0, card.detect1}) {
        if (relative == nullptr) {
            continue;
        }
        const auto path = repo / relative;
        if (path_exists(path)) {
            return path;
        }
    }
    return std::nullopt;
}

std::vector<std::size_t> filtered_tool_indices(const ToolCategory* category) {
    std::vector<std::size_t> indices;
    const auto& cards = tool_cards();
    for (std::size_t index = 0; index < cards.size(); ++index) {
        if (category == nullptr || cards[index].category == *category) {
            indices.push_back(index);
        }
    }
    return indices;
}

}  // namespace chaos
