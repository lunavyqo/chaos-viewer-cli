#include "chaos/prompt.hpp"

#include "chaos/util.hpp"

#include <fmt/format.h>

namespace chaos {
namespace {

std::string prompt_header(const ProjectConfig& project, std::size_t count, const PromptOptions& options);
std::string draft_policy_block(const PromptOptions& options);
std::string ida_mcp_function_block(const ChaosFunction& function, const PromptOptions& options);
std::string prompt_footer(const ProjectConfig& project, std::size_t count, const PromptOptions& options);
std::string pr_policy_block(const std::string& author, const std::string& github_target);

const char* yes_no(bool value) { return value ? "true" : "false"; }

std::string sim_text(const std::optional<double>& sim) { return sim ? format_f64(*sim) : "undefined"; }

constexpr std::size_t max_disasm_lines = 90;

std::string nonempty_or(const std::optional<std::string>& value, std::string_view fallback) {
    if (!value) {
        return std::string(fallback);
    }
    const std::string trimmed = trim_copy(*value);
    if (trimmed.empty()) {
        return std::string(fallback);
    }
    return trimmed;
}

}  // namespace

std::string prompt_header_with_provenance(const ProjectConfig& project, std::size_t count, const std::string& author, std::string_view session_scope,
                                          std::size_t batch_size, const PromptOptions& options) {
    std::string base = prompt_header(project, count, options);
    std::string author_line;
    if (author == "YOUR_GITHUB_LOGIN") {
        author_line =
            "  author     = REQUIRED credit field: operator GitHub login (same as classic chaos-viewer).\n"
            "               Put it on MATCH_RESULT.author — NOT inside matchProvenance.";
    } else {
        author_line = "  author     = REQUIRED credit: already set to \"" + author +
                      "\" (GitHub login).\n"
                      "               Put this on MATCH_RESULT.author — NOT inside matchProvenance. Same field as contributor colors.";
    }
    std::string scope_line;
    if (session_scope == "focused") {
        scope_line = "  sessionScope = focused  (this prompt is for ONE function; batchSize=" + std::to_string(batch_size) +
                     ")\n"
                     "               Keep sessionScope=focused and batchSize=1 on every MATCH_RESULT.";
    } else {
        scope_line = "  sessionScope = batch  (this prompt covers " + std::to_string(batch_size) +
                     " functions together)\n"
                     "               Keep sessionScope=batch and batchSize=" +
                     std::to_string(batch_size) +
                     " on every MATCH_RESULT.\n"
                     "               Do not claim focused unless you later re-ran a solo session for one function.";
    }
    base += R"TXT(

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

)TXT";
    base += scope_line;
    base += R"TXT(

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

)TXT";
    base += author_line;
    base += R"TXT(

TOKEN RULES for matchProvenance (ai):
  - model:   GOOD: grok-4.5  claude-opus-4   BAD: "Grok 4.5"
  - harness: GOOD: grok-build  cursor-agent  BAD: "Grok Build"
  - reasoning: max | xhigh | high | medium | low | none  (max is highest)
  Do NOT put the operator name in matchProvenance (no `by` field).

Do NOT invent a match. VERIFY until MATCH.
Do NOT omit MATCH_RESULT because the try was "useless" — useless tries are data.
Do NOT put secrets or full chain-of-thought dumps into the log.
)TXT";
    return base;
}

std::string prompt_provenance_block(const ChaosFunction& function, const FunctionDetail* detail, const std::string& author, std::string_view session_scope,
                                    std::size_t batch_size, const PromptOptions& options) {
    const char* author_comment = author == "YOUR_GITHUB_LOGIN" ? "# REQUIRED GitHub login for credit (classic author field). Replace placeholder."
                                                               : "# REQUIRED GitHub login for credit — keep this value (claims / env).";
    const bool used_near_miss = resolve_near_miss_draft(function, detail, options).has_value();
    const bool used_ghidra = resolve_hexrays_draft(function, options).has_value() || resolve_ghidra_draft(function, detail, options).has_value();
    const char* base_kind = "scratch";
    if (used_near_miss && used_ghidra) {
        base_kind = "mixed";
    } else if (used_near_miss) {
        base_kind = "near_miss_draft";
    } else if (used_ghidra) {
        base_kind = "ghidra_scaffold";
    }
    const std::string model = nonempty_or(options.provenance_model, "grok-4.5");
    const std::string reasoning = nonempty_or(options.provenance_reasoning, "high");
    const std::string harness = nonempty_or(options.provenance_harness, "grok-build");
    return fmt::format(
        "----------------------------------------------------------------------\n"
        "MATCH_RESULT — emit ONE node per function for THIS try\n"
        "(even if status=no_progress / compile_error / failed)\n"
        "\n"
        "Tree fields (attemptId / parentAttemptId / base) separate siblings and\n"
        "branches so a later reader can rebuild the attempt tree — not a flat diary.\n"
        "\n"
        "```yaml\n"
        "MATCH_RESULT:\n"
        "  schemaVersion: 1\n"
        "  # --- identity (required — stable keys for the attempt log) ---\n"
        "  functionId: \"{id}\"            # atlas function.id — NOT optional; not name alone\n"
        "  function: {name}              # display name (may change; functionId does not)\n"
        "  module: {module}\n"
        "  addr: \"0x{addr:x}\"\n"
        "  size: {size}\n"
        "  attemptId: \"01JEXAMPLE0000000000000000\"  # UNIQUE this node: ULID/UUID (never a1/try2)\n"
        "  parentAttemptId: null         # null = new root; else a real prior attemptId for this functionId\n"
        "  status: no_progress   # matched | near_miss | no_progress | compile_error | failed | skipped\n"
        "  # --- attempt tree base ---\n"
        "  base:\n"
        "    kind: {base_kind}           # scratch | previous_attempt | near_miss_draft | ghidra_scaffold | matched_sibling | mixed\n"
        "    # attemptId: \"01J…\"         # set when kind=previous_attempt (same as parentAttemptId)\n"
        "    # divergences: 40           # score of the base you started from, if known\n"
        "  # DRAFT SOURCES (required — two independent trackers; both may be true):\n"
        "  usedNearMissDraft: {used_near_miss}   # this try OR any ancestor (inherit from parent)\n"
        "  usedGhidraDraft: {used_ghidra}     # this try OR any ancestor (inherit from parent)\n"
        "  # Pre-filled from what this prompt included. If parentAttemptId is set and the\n"
        "  # parent had a tracker true, KEEP it true even if you did not re-open that draft.\n"
        "  # REQUIRED every run (same tier as model/harness — never omit):\n"
        "  sessionScope: {session_scope}   # focused | batch\n"
        "  batchSize: {batch_size}         # 1 if focused; N if batch\n"
        "  # WHO (classic credit — required when status=matched; preferred always):\n"
        "  author: \"{author}\"            {author_comment}\n"
        "  # HOW this try was run (required for kind=ai on every attempt).\n"
        "  # model / reasoning / harness are pre-filled from the Prompt pickers (m / y / w).\n"
        "  # Change them only if this try actually used different settings.\n"
        "  matchProvenance:\n"
        "    kind: ai                    # ai | human\n"
        "    model: \"{model}\"            # slug; NOT display names like \"Grok 4.5\"\n"
        "    reasoning: \"{reasoning}\"    # max | xhigh | high | medium | low | none\n"
        "    harness: \"{harness}\"        # slug; NOT display names like \"Grok Build\"\n"
        "  # Score this try when known (still log if null / no improvement):\n"
        "  divergences: null             # int instruction divergence, or null if un scored\n"
        "  prevBestDivergences: null     # best known before this try, if any\n"
        "  improvedNearMiss: false       # true only if divergences < prevBestDivergences\n"
        "  note: \"\"                      # what changed vs parent (regs, types, idea). NEVER name IDA / Hex-Rays / MCP / decompiler\n"
        "  # If near_miss and you have a draft (path or inline for the operator):\n"
        "  # nearMiss:\n"
        "  #   divergences: <int>\n"
        "  #   c_source: |\n"
        "  #     ...\n"
        "```\n"
        "\n"
        "Example after a few tries (sketch only — emit the YAML node, not this art):\n"
        "  functionId=arm9:0x20009e0\n"
        "  01JA…  near_miss div=40   parent=null   usedNearMiss=false usedGhidra=false\n"
        "  01JB…  no_progress        parent=01JA…  usedNearMiss=true  (edited prior tip, no win)\n"
        "  01JC…  near_miss div=12   parent=01JA…  usedGhidra=true    improvedNearMiss=true\n"
        "  01JD…  matched            parent=01JC…  usedNearMiss=true\n",
        fmt::arg("id", function.id), fmt::arg("name", function.name), fmt::arg("module", function.module), fmt::arg("addr", function.addr),
        fmt::arg("size", function.size), fmt::arg("base_kind", base_kind), fmt::arg("used_near_miss", yes_no(used_near_miss)),
        fmt::arg("used_ghidra", yes_no(used_ghidra)), fmt::arg("session_scope", session_scope), fmt::arg("batch_size", batch_size),
        fmt::arg("author", author), fmt::arg("author_comment", author_comment), fmt::arg("model", model), fmt::arg("reasoning", reasoning),
        fmt::arg("harness", harness));
}

std::string prompt_footer_with_provenance(const ProjectConfig& project, std::size_t count, const PromptOptions& options, const std::string& author,
                                          std::string_view session_scope, std::size_t batch_size) {
    std::string lines = prompt_footer(project, count, options);
    std::string author_rule;
    if (author == "YOUR_GITHUB_LOGIN") {
        author_rule =
            "   - author → on MATCH_RESULT.author (classic credit). Required when matched.\n"
            "             Replace YOUR_GITHUB_LOGIN. Not inside matchProvenance.";
    } else {
        author_rule = "   - author → use \"" + author +
                      "\" on MATCH_RESULT.author when known/matched.\n"
                      "             Not inside matchProvenance.";
    }
    lines += "\n\n======================================================================\nBEFORE YOU FINISH\n======================================================================\n";
    lines += "1. For EACH function, emit a filled MATCH_RESULT **node** for this try.\n";
    lines += "2. Identity (required): schemaVersion=1, functionId (atlas id), unique attemptId\n";
    lines += "   (ULID/UUID — never a1/try2), parentAttemptId, base. Do NOT log wall-clock times.\n";
    lines += "3. Draft trackers (required, independent): usedNearMissDraft and usedGhidraDraft.\n";
    lines += "   Pre-filled from this prompt; INHERIT true from parentAttemptId's node if the\n";
    lines += "   parent had that flag true (Ghidra/near-miss lineage sticks until a true restart\n";
    lines += "   with parentAttemptId=null and no draft used).\n";
    lines += "4. status must reflect reality:\n";
    lines += "   - matched only after verify MATCH\n";
    lines += "   - near_miss only when the tip improves (improvedNearMiss: true)\n";
    lines += "   - same-or-worse / no win → no_progress (prefer that over silence)\n";
    lines += "5. ALWAYS set sessionScope=" + std::string(session_scope) + " and batchSize=" + std::to_string(batch_size) + " on every\n";
    lines += "   MATCH_RESULT (every function, every try) — not optional; like model/harness.\n";
    lines += "   focused = solo session; batch = multi-function session.\n";
    lines += "6. Tree links:\n";
    lines += "   - parentAttemptId = the node you actually edited/built from\n";
    lines += "   - no_progress under the same parent as siblings of later improved tries\n";
    lines += "   - after an improved near_miss, continue with parent = that new node\n";
    lines += "7. If status=matched (verify says MATCH):\n";
    lines += "   - matchProvenance kind=ai → model + reasoning + harness (slug tokens)\n";
    lines += "   - matchProvenance kind=human → no model fields; optional note only\n";
    lines += author_rule + "\n";
    lines += "8. If the tip improved: status=near_miss, include divergences (+ draft when\n";
    lines += "   available), improvedNearMiss: true. If score did NOT beat prevBest →\n";
    lines += "   status=no_progress (still log the dead-end sibling; improvedNearMiss: false).\n";
    lines += "9. MUST call tools/log_attempt.py after EVERY try (not only matches). Pass\n";
    lines += "   model + reasoning + harness for kind=ai, session-scope + batch-size,\n";
    lines += "   parent-attempt-id when forking a tip, --used-near-miss-draft /\n";
    lines += "   --used-ghidra-draft when true. Prefer --src on near_miss so tip C lands in\n";
    lines += "   nearmiss/db.jsonl. Do not only paste MATCH_RESULT in chat — the log tool\n";
    lines += "   writes the durable store. Preserve functionId / attemptId / parentAttemptId\n";
    lines += "   / base / usedNearMissDraft / usedGhidraDraft. Never log wall-clock times.\n";
    lines += "10. On MATCH: call stamp_provenance (or bank when it stamps how) with the same\n";
    lines += "    AI model + reasoning + harness. That is NOT a new try and does NOT replace\n";
    lines += "    log_attempt for the session. If bank is only fan-out JSON verify, use\n";
    lines += "    stamp_provenance when present.\n";
    lines += "11. PRs: always **draft**, two tracks (see PR POLICY below). PR author = `author`.\n";
    lines += "    MATCH (`match:` title) = byte-identical src/ only. PROGRESS (`wip:` title) =\n";
    lines += "    near-miss C + try/attempt logs only. Reuse only an existing **draft** on\n";
    lines += "    that track. Never push to a ready/non-draft PR. If the only PR on a track\n";
    lines += "    is ready (not draft), open a **new draft** — do not add to the ready one.\n";
    lines += "12. Before / while working: pull the latest changes, review, and work from there.\n";
    lines += "    Assume all local files are stale until you have pulled and reviewed.\n";
    lines += "13. Claims + cleanup (same as default footer — still required here):\n";
    lines += "    - You must have claimed via CLAIMS.md and/or the live API before work.\n";
    lines += "    - On byte-identical MATCH: do NOT unclaim/release that function — set\n";
    lines += "      CLAIMS.md status to **done** (keep credit). Only release/unclaim work you\n";
    lines += "      did **not** match.\n";
    lines += "    - On exit without MATCH: release API locks / mark CLAIMS.md released.\n";
    lines += "    - Tree-kill any permuter / grind processes you started. Do not leave workers.\n";
    lines += "14. Results stay tool-silent. MATCH_RESULT.note, log_attempt notes, PR title/body,\n";
    lines += "    and claim notes must NOT mention IDA, Hex-Rays, idalib, MCP, idb_open,\n";
    lines += "    decompile, or \"decompiler\". usedGhidraDraft already records that source.\n";
    lines += "    Write about the C change only.\n";
    lines += "\n";
    lines += "Refuse to claim \"matched\" without verify succeeding.\n";
    lines += "Never skip logging a failed/empty try — it is a leaf on the tree.\n";
    lines += "Never reuse attemptId. Never key history by function name alone — use functionId.\n";
    lines += "Never skip CLAIMS.md / permuter shutdown because the try failed.\n";
    lines += "Never unclaim a function you matched byte-identical.\n";
    lines += "Never mention IDA / Hex-Rays / MCP / decompiler in notes or other results.\n";
    return lines;
}

namespace {

std::string prompt_header(const ProjectConfig& project, std::size_t count, const PromptOptions& options) {
    const std::string name = project.name.empty() ? "decomp" : project.name;
    std::vector<std::string> lines;
    if (count == 1) {
        lines.push_back("Match one " + name + " function to the retail binary, byte-for-byte.");
    } else {
        lines.push_back("Match " + std::to_string(count) + " " + name + " functions to the retail binary, byte-for-byte.");
    }
    if (project.setup) {
        lines.emplace_back();
        std::string setup = *project.setup;
        const auto pos = setup.find("{github}");
        if (pos != std::string::npos) {
            setup.replace(pos, 8, project.github);
        }
        lines.push_back("SETUP (once): " + setup);
    }
    if (project.compiler) {
        lines.emplace_back();
        lines.push_back("COMPILER: " + *project.compiler);
    }
    if (project.cpp_note) {
        lines.push_back(*project.cpp_note);
    }
    if (project.read_first) {
        lines.emplace_back();
        lines.push_back("READ FIRST: " + *project.read_first);
    }
    lines.emplace_back();
    lines.push_back(draft_policy_block(options));
    return join_strings(lines, "\n");
}

std::string draft_policy_block(const PromptOptions& options) {
    std::vector<std::string> lines = {
        "======================================================================",
        "DRAFT POLICY (operator toggles — two effects each)",
        "======================================================================",
        "1) PROMPT BODY: near-miss / decompiler C is either INCLUDED below or NOT.",
        "2) WORK RULES: you MUST / MUST NOT use those sources (including local files).",
        "",
        options.include_near_miss_draft ? "Near-miss / NONMATCHING: INCLUDE when available + YOU MUST USE (allowed)"
                                        : "Near-miss / NONMATCHING: NOT included + YOU MUST NOT USE (forbidden on disk too)",
        options.include_ghidra_draft ? "Decompiler (Hex-Rays C / Ghidra C): INCLUDE + YOU MUST USE (allowed)"
                                     : "Decompiler (Hex-Rays C / Ghidra C): OFF + YOU MUST NOT USE",
        "",
    };
    if (options.include_near_miss_draft) {
        lines.push_back(
            "NEAR-MISS ON: Prefer C blocks marked \"NEAR-MISS DRAFT — INCLUDED\". You may also open nearmiss/db.jsonl tips, // NONMATCHING, or scratch for these functions. Still VERIFY to MATCH.");
    } else {
        lines.push_back(
            "NEAR-MISS OFF: No near-miss C is pasted. Do NOT open nearmiss/db.jsonl, src/** NONMATCHING, scratch/, or similar tips — even if the repo has them.");
    }
    if (options.include_ghidra_draft) {
        lines.push_back("DECOMPILER ON (two ways — use both when you can):");
        lines.push_back(
            "  A) LIVE HEX-RAYS C (same job as Ghidra — REQUIRED when MCP has decompile). IDA is only the host that opens the binary (idb_open). The product you must use is Hex-Rays C from decompile(), NOT IDA disassembly. Do NOT call MCP disasm as a substitute — TARGET DISASSEMBLY is already in this prompt.");
        lines.push_back(
            "     idb_list() empty is NORMAL. The host starts with no database. That is NOT a reason to skip Hex-Rays. Stopping after an empty list without idb_open + decompile is a failed step.");
        lines.push_back("     Required sequence for EACH function in this prompt:");
        lines.push_back("       1. idb_list() — if a session already covers this module, reuse it.");
        lines.push_back(
            "       2. If empty or no session for this module: idb_open the file named in the per-function IDA block (absolute path under LOCAL DECOMP REPOSITORY; extracted/ may be a symlink). preferred_session_id = the FUNCTION module name (arm9, ov001, …). idb_open has NO image_base / processor args. Overlay RAW .bin files open at 0x0 as the WRONG ISA — define_code and decompile then fail. Prefer extracted/ida/ovNNN.elf (Chaos writes this ARM ELF at the ROM load address). arm9 → extracted/arm9_dec.bin (base 0x02004000). Never idb_open a raw overlay .bin when an .elf is listed.");
        lines.push_back(
            "       3. decompile(FUNCTION ROM addr, database=<session id from idb_open or idb_list>) — this IS Hex-Rays C (use it like a Ghidra scaffold). Paths are NOT valid as database=. If warmup imagebase is 0x0: delete any sibling *.bin.i64 (poisoned raw-bin IDB), open the .elf instead, and only then fall back to decompile(file_offset).");
        lines.push_back(
            "       4. First decompile() is a guess on the current IDB — there is no quality slider. If the C is mushy AND typing would help: define_func (correct bounds), set_type / declare_type (prototype, structs), then force_recompile and decompile again. Skip that loop when the first C is already a usable scaffold.");
        lines.push_back(
            "       5. Hex-Rays is a helper, not the matcher. Do NOT only massage decompiler C. Use TARGET DISASSEMBLY, sibling, your own rewrite, and verify. Bank only what verify says MATCH. Never bank decompiler C as-is. Do not grind on IDA listing.");
        lines.push_back(
            "  B) DUMPED FILES: Prefer blocks marked \"HEX-RAYS … INCLUDED\" (hexrays_out/) then \"GHIDRA … INCLUDED\" (ghidra_out/). Same rewrite rule. Dumps do not replace step A when MCP tools exist.");
    } else {
        lines.push_back(
            "DECOMPILER OFF: No Hex-Rays/Ghidra C is pasted. Do NOT call decompile (Hex-Rays). Do NOT call MCP disasm as a stand-in. Do NOT open hexrays_out/ or ghidra_out/ — even if present.");
    }
    lines.emplace_back();
    lines.push_back(
        "If both OFF: fresh try from TARGET DISASSEMBLY only. Respect the USE / MUST NOT rules above for every attempt. MATCH_RESULT usedNearMissDraft / usedGhidraDraft must match what you actually used.");
    return join_strings(lines, "\n");
}

std::string ida_mcp_function_block(const ChaosFunction& function, const PromptOptions& options) {
    const std::string addr_plain = "0x" + format_hex(function.addr);
    const std::string addr_pad = "0x" + format_hex_pad(function.addr, 8);
    const auto candidates = ida_bin_candidates(function.module);
    std::optional<std::uint32_t> base;
    std::optional<std::filesystem::path> found;
    if (options.local_repo) {
        base = module_image_base(*options.local_repo, function.module);
        found = resolve_ida_bin(*options.local_repo, function.module);
    }
    std::string open_line = found ? "  idb_open THIS FILE: " + path_to_utf8(*found) : "  idb_open first existing: " + join_strings(candidates, " · ");
    std::string loc_line = "  image_base=unknown (read extracted/dsd/arm9_overlays/overlays.yaml)";
    if (base) {
        const auto offset = function.addr >= *base ? function.addr - *base : 0;
        loc_line = "  image_base=0x" + format_hex_pad(*base, 8) + "  file_offset=0x" + format_hex(offset) +
                   "  (decompile file_offset ONLY if warmup imagebase is 0x0)";
    }
    std::string raw_warn;
    if (overlay_index(function.module)) {
        raw_warn =
            "  RAW overlay .bin opens at 0x0 with the WRONG processor — do not open it.\n"
            "         If a sibling *.bin.i64 exists from a previous raw open, DELETE it (poisoned).\n";
    }
    return "HEX-RAYS FOR THIS FUNCTION (decompile = Hex-Rays C; IDA only opens the file):\n"
           "         idb_list empty is NORMAL — then you MUST idb_open, then decompile.\n"
           "         Do NOT use MCP disasm — that is IDA listing, not Hex-Rays C.\n"
           "         module=" +
           function.module + "  addr=" + addr_plain + " (also " + addr_pad + ")\n"
           "         " +
           loc_line + "\n"
           "         " +
           open_line + "\n"
           "         " +
           raw_warn + "preferred_session_id=" + function.module +
           "\n"
           "         then: decompile(" +
           addr_pad +
           ", database=<session id from idb_open/idb_list>)  ← Hex-Rays C\n"
           "         If first C is mushy: types/bounds → force_recompile → decompile again.\n"
           "         Helper only — do not only use Hex-Rays; rewrite yourself and verify.\n"
           "         Do not pass a file path as database=.\n"
           "         Do NOT write IDA / Hex-Rays / MCP / decompiler into MATCH_RESULT.note or other results.";
}

std::string pr_policy_block(const std::string& author, const std::string& github_target) {
    return "PR POLICY (two draft tracks — never mix files):\n"
           "Every new PR MUST be a **draft** (`gh pr create --draft`). Do not mark ready-for-review unless the operator asks.\n"
           "Fork if needed and open against the default branch" +
           github_target +
           ".\n"
           "\n"
           "Reuse is DRAFT-ONLY. A ready / non-draft PR (GitHub \"Open\", isDraft=false) is sealed — do NOT push, add commits, or pile more matches/logs onto it, even if it is still unmerged. Check `isDraft` / `gh pr view --json isDraft`.\n"
           "\n"
           "1) MATCH track — only verified byte-identical matches (banked src/ C). Title MUST start with `match:` (note compiler pin + function address). Reuse: if you already have an unmerged **draft** PR titled `match:`* from this author/name (\"" +
           author +
           "\" / your fork), do NOT open another match draft. Push onto that draft branch, add the new match(es), resolve conflicts with the default branch. If the only `match:` PR is ready (not draft), open a **new draft** — do not add to the ready PR.\n"
           "\n"
           "2) PROGRESS track — near-miss C, NONMATCHING, nearmiss/db.jsonl, match_attempts.jsonl / try logs (no MATCH src/). Title MUST start with `wip:`. Reuse: if you already have an unmerged **draft** PR titled `wip:`* from this author/fork, do NOT open another progress draft. Push tips/logs onto that draft branch. If the only `wip:` PR is ready (not draft), open a **new draft** — do not add to the ready PR.\n"
           "\n"
           "Never put a match on a `wip:` PR. Never put try logs or near-misses on a `match:` PR. Never add to a ready PR. PR author should match `author`. Land progress (`wip:`) even when this session did not MATCH.";
}

std::string prompt_footer(const ProjectConfig& project, std::size_t count, const PromptOptions& options) {
    std::vector<std::string> lines{""};
    if (project.rules) {
        lines.push_back("Rules: " + *project.rules);
    }
    lines.emplace_back();
    auto claims = claims_and_cleanup_block(project, count, options.claims_session ? &*options.claims_session : nullptr);
    lines.insert(lines.end(), claims.begin(), claims.end());
    const std::string target = project.github.empty() ? "" : " to " + project.github;
    lines.emplace_back();
    const char* multi = count > 1 ? " for each function, one at a time (verify before moving on)" : "";
    lines.push_back(std::string("Matched means byte-identical - iterate until the verify command reports a MATCH") + multi + ".");
    lines.push_back(pr_policy_block(operator_github_handle(options), target));
    lines.push_back("Pull the latest changes, review, and work from there. Assume all local files are stale until you have pulled and reviewed.");
    if (options.include_near_miss_draft && project.near_miss_note) {
        lines.emplace_back();
        lines.push_back(*project.near_miss_note);
    }
    return join_strings(lines, "\n");
}

}  // namespace

std::string prompt_section(const ProjectConfig& project, const ChaosFunction& function, const FunctionDetail* detail, const PromptOptions& options) {
    std::vector<std::string> lines;
    lines.push_back(std::string(70, '='));
    lines.push_back("FUNCTION: " + function.name + "   module: " + function.module + "   addr: 0x" + format_hex(function.addr) + "   size: " +
                    format_u64(function.size) + " bytes");
    if (project.verify_command) {
        lines.emplace_back("VERIFY every attempt (relocation-aware byte compare):");
        lines.push_back("  " + fill_template(*project.verify_command, project, function));
    }
    if (function.sibling) {
        lines.push_back("CLOSEST MATCHED SIBLING (opcode similarity " + sim_text(function.sim) + "): src/" + *function.sibling +
                        ".c[pp] - use it as your scaffold.");
    }
    if (function.floor) {
        lines.push_back("WARNING: previously parked as \"" + *function.floor + "\" - check the sec 6e-6g levers before grinding.");
    }
    lines.emplace_back();
    lines.push_back(std::string("DRAFTS FOR THIS FUNCTION: near-miss ") + (options.include_near_miss_draft ? "USE (allowed)" : "DO NOT USE") +
                    " · Ghidra " + (options.include_ghidra_draft ? "USE (allowed)" : "DO NOT USE"));
    if (const auto near = resolve_near_miss_draft(function, detail, options)) {
        lines.emplace_back();
        const std::string div = near->draft_div ? format_u64(*near->draft_div) : "undefined";
        std::string via;
        if (near->source == "nearmiss_db") {
            via = " (from local nearmiss/db.jsonl)";
        } else if (near->source == "details") {
            via = " (from details draft)";
        }
        lines.push_back("NEAR-MISS DRAFT — INCLUDED BELOW" + via + ". USE IT as the starting C (" + div +
                        " instruction(s) from matching). Do not re-decompile from scratch. Still VERIFY to MATCH. You may also open related // NONMATCHING / scratch under src/ for this function only.");
        lines.emplace_back("```c");
        lines.push_back(trim_end_copy(near->text));
        lines.emplace_back("```");
    } else if (options.include_near_miss_draft) {
        lines.push_back(
            "NEAR-MISS: USE is allowed, but no near-miss C was attached in this prompt. You may open local nearmiss/db.jsonl tip, NONMATCHING, or scratch for this function if present; otherwise start from disasm.");
    } else {
        lines.push_back(
            "NEAR-MISS: DO NOT USE — C not included below. Do NOT open nearmiss/db.jsonl, src/** NONMATCHING, scratch/, or other near-miss tips for this function even if present on disk.");
    }
    if (const auto hexrays = resolve_hexrays_draft(function, options)) {
        lines.emplace_back();
        lines.push_back(
            "HEX-RAYS DECOMPILER DRAFT — INCLUDED BELOW. USE IT for structure/types/callees only (approximate — NOT a match). Still run live Hex-Rays decompile (idb_open if idb_list is empty, then decompile) when those tools exist — live C is fresher. REWRITE until verify MATCH.");
        lines.emplace_back("```c");
        lines.push_back(trim_end_copy(*hexrays));
        lines.emplace_back("```");
    } else if (options.include_ghidra_draft) {
        lines.emplace_back();
        lines.push_back(
            "HEX-RAYS DUMP: none attached (no hexrays_out/0x….c). That does not excuse skipping MCP. If idb_list / idb_open / decompile exist, run the required sequence for this addr (empty idb_list → idb_open → decompile).");
    }
    if (options.include_ghidra_draft) {
        lines.emplace_back();
        lines.push_back(ida_mcp_function_block(function, options));
    }
    if (const auto ghidra = resolve_ghidra_draft(function, detail, options)) {
        lines.emplace_back();
        lines.push_back(
            "GHIDRA DECOMPILER DRAFT — INCLUDED BELOW. USE IT for structure/types/callees only (approximate — NOT a match). REWRITE until verify MATCH. Local ghidra_out/ also OK.");
        lines.emplace_back("```c");
        lines.push_back(trim_end_copy(*ghidra));
        lines.emplace_back("```");
    } else if (options.include_ghidra_draft) {
        lines.push_back(
            "GHIDRA: USE is allowed, but no Ghidra scaffold was attached in this prompt. You may open local ghidra_out/0x….c for this addr if it exists; else ignore Ghidra.");
    } else {
        lines.push_back(
            "DECOMPILER: DO NOT USE — no Hex-Rays/Ghidra C below. Do NOT open hexrays_out/ or ghidra_out/ or call decompile for this function.");
    }
    if (detail && detail->disasm && !detail->disasm->empty()) {
        const auto& disasm = *detail->disasm;
        const bool truncated = disasm.size() > max_disasm_lines;
        std::vector<std::string> body;
        if (truncated) {
            body.insert(body.end(), disasm.begin(), disasm.begin() + static_cast<std::ptrdiff_t>(max_disasm_lines));
            body.push_back("... (" + std::to_string(disasm.size() - max_disasm_lines) +
                           " more lines omitted to keep this prompt pasteable - in the repo run  python tools/abrow.py --name " + function.name +
                           "  for the full annotated listing)");
        } else {
            body = disasm;
        }
        lines.emplace_back();
        if (truncated) {
            lines.push_back("TARGET DISASSEMBLY (first " + std::to_string(max_disasm_lines) + " of " + std::to_string(disasm.size()) +
                            " lines, annotated):");
        } else {
            lines.emplace_back("TARGET DISASSEMBLY (annotated, callees resolved):");
        }
        lines.emplace_back("```");
        lines.insert(lines.end(), body.begin(), body.end());
        if (detail->pool && !detail->pool->empty()) {
            lines.emplace_back();
            lines.emplace_back("pool slots:");
            std::size_t shown = 0;
            for (const auto& slot : *detail->pool) {
                if (shown >= 40) {
                    break;
                }
                lines.push_back("  " + slot);
                ++shown;
            }
        }
        lines.emplace_back("```");
    }
    return join_strings(lines, "\n");
}

std::vector<std::string> claims_and_cleanup_block(const ProjectConfig& project, std::size_t count, const ClaimsSession* session) {
    const char* each = count > 1 ? "EACH function above" : "the function above";
    const std::string handle = session && !session->handle.empty() ? session->handle : "YOUR_HANDLE";
    std::vector<std::string> lines = {
        "======================================================================",
        "REQUIRED — CLAIMS (do this BEFORE writing code; do not skip)",
        "======================================================================",
        "Human and agent workers coordinate via CLAIMS.md at the decomp repo root.",
        "Ignoring claims wastes parallel effort. Treat this as a hard gate.",
        "",
        "BEFORE matching / editing:",
        "  0. Pull the latest changes, review, and work from there. Assume all local files are stale (working tree, branches, cached copies) until you have pulled and reviewed the default branch / remote tip.",
        "  1. Open and read CLAIMS.md (repo root). Note active rows.",
        std::string("  2. For ") + each +
            ": if someone else already has an active claim on that module/addr range, SKIP it (do not match over their claim). Rows whose Who is \"" +
            handle + "\" or \"" + handle + " (…)\" / \"" + handle + "/…\" are YOUR locks (same GitHub login) — treat them as yours (renew / done / release). Do not skip them.",
        "  3. Claim your work under handle \"" + handle + "\" BEFORE the first edit:",
        "     Who/handle MUST be exactly \"" + handle +
            "\" (the operator GitHub login). Do NOT write \"" + handle + " (Grok)\", \"" + handle + " (Claude)\", \"" + handle +
            "/agent\", or any model/harness suffix. Those decorations make the lock look like someone else and then nothing releases it.",
        "     a) Prefer the live claims API when a key is provided below (try-lock).",
        "     b) Always keep CLAIMS.md honest: add/update a table row for your range/function(s) — Range, Who, date, status=active — even if the API also holds a lock. Who = the exact handle above, nothing else.",
        "     c) If tools/claims.py exists and you have CLAIMS_API_KEY / claims_key.txt, you may use: python tools/claims.py lock --module … --start 0x… --end 0x…",
        "  4. Do not start matching until the claim is recorded (API and/or CLAIMS.md).",
        "",
        "WHILE working:",
        "  - Renew API locks if you hold claim ids (TTL is finite).",
        "  - Do not expand into unclaimed ranges without claiming them first.",
        "",
        "WHEN FINISHED (match, near-miss park, give-up, or session end) — MANDATORY:",
        "  1. CLAIMS after a BYTE-IDENTICAL MATCH (verify reports MATCH):",
        "     - Do NOT unclaim / release / drop the claim for that function.",
        "     - Keep credit: set CLAIMS.md status to **done** (or equivalent), with a short note that it matched — never status=released and never delete the row as if you abandoned the work.",
        "     - If the live API still holds a lock on a fully matched range, prefer leaving credit intact (done) over release; do **not** unclaim a match.",
        "  2. CLAIMS after give-up / no match / session end without MATCH:",
        "     - Release every API lock you took (POST …/release or tools/claims.py release).",
        "     - Update CLAIMS.md: status=released (or remove the row). Do not leave stale active rows on abandoned work.",
        "  3. Stop every decomp-permuter process you started (see below).",
    };
    if (project.claims_api && !trim_copy(*project.claims_api).empty() && session != nullptr) {
        std::string api = trim_copy(*project.claims_api);
        while (!api.empty() && api.back() == '/') {
            api.pop_back();
        }
        lines.emplace_back();
        lines.push_back("CLAIMS API KEY (send as X-Api-Key on every write): " + session->token);
        lines.push_back("API base: " + api);
        lines.push_back(std::string("For ") + each + ": POST " + api +
                        "/try-lock with JSON {\"module\": \"<module>\", \"start\": \"0x<addr>\", \"end\": \"0x<addr+size>\", \"handle\": \"" + handle +
                        "\", \"note\": \"optional\"}.");
        lines.push_back("Save claim.id; renew: POST " + api + "/{id}/renew {\"handle\":\"" + handle + "\"} · release: POST " + api +
                        "/{id}/release same body.");
        lines.push_back("Conflict → skip that function. 401 → key expired; fall back to CLAIMS.md only and tell the operator to re-sign-in. Full contract: GET " +
                        api + "/instructions.");
        lines.emplace_back("API lock does NOT replace CLAIMS.md — still update the markdown table.");
    } else if (project.claims_api && !trim_copy(*project.claims_api).empty()) {
        lines.emplace_back();
        lines.push_back("Live claims API is configured (" + *project.claims_api +
                        ") but no session key is in this prompt — use CLAIMS.md (and tools/claims.py if the operator set CLAIMS_API_KEY).");
    } else {
        lines.emplace_back();
        lines.emplace_back("No live claimsApi in project config — CLAIMS.md is the coordination surface. Do not invent an API host.");
    }
    lines.emplace_back();
    lines.emplace_back("======================================================================");
    lines.emplace_back("REQUIRED — PERMUTER / BACKGROUND JOB CLEANUP");
    lines.emplace_back("======================================================================");
    lines.emplace_back("If you run tools/permuter (permuter.py, crunch.py, batch.py, import_func, etc.):");
    lines.emplace_back("  - The permuter spawns worker PROCESSES (-j). Killing only the parent or exiting the chat leaves them running and they burn CPU/RAM.");
    lines.emplace_back("  - When the job ends (match, timeout, give-up, or you stop the session), STOP THE WHOLE PROCESS TREE before you finish:");
    lines.emplace_back(
        "      Unix/macOS: kill the process group (e.g. kill -- -PGID) or pkill -P <parent_pid> then kill <parent_pid>; confirm with pgrep/ps that no permuter.py / mwccarm worker remains.");
    lines.emplace_back("      Windows: taskkill /F /T /PID <pid> (tree kill).");
    lines.emplace_back("  - Prefer a hard time budget + tree-kill on timeout (same pattern as tools/permuter/crunch.py). Never leave permuters running after the task ends.");
    lines.emplace_back("  - Same rule for any other long-running grind you started (crack loops, overnight sweeps): shut them down on exit.");
    return lines;
}

}  // namespace chaos
