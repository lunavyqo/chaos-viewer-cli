#include "chaos/cpp_migrate.hpp"
#include "chaos/prompt.hpp"
#include "chaos/util.hpp"

#include "temp_dir.hpp"

#include <doctest/doctest.h>

#include <algorithm>

namespace {

chaos::ProjectConfig sample_project() {
    chaos::ProjectConfig project;
    project.name = "demo";
    project.github = "https://github.com/you/demo";
    project.setup = "clone {github}";
    project.compiler = "mwccarm -O4,p";
    project.verify_command = "python tools/match.py --func {name} --addr 0x{addrHex} --size 0x{sizeHex}";
    project.read_first = "README.md";
    project.rules = "no ROM";
    project.near_miss_note = "save drafts";
    return project;
}

chaos::ChaosFunction sample_fn() {
    chaos::ChaosFunction function;
    function.id = "arm9:0x20009e0";
    function.module = "arm9";
    function.name = "func_020009e0";
    function.addr = 0x020009e0ULL;
    function.size = 0x78;
    function.sim = 0.87;
    function.sibling = "func_scaffold";
    return function;
}

}  // namespace

TEST_CASE("stock prompt shape and quick addition") {
    chaos::FunctionDetail detail;
    detail.disasm = std::vector<std::string>{"  020009e0:  ldr      r0, [pc, #0x6c]", "  020009e4:  ldr      r1, [r0]"};
    detail.draft = "int f(void) { return 0; }\n";
    detail.draft_div = 2;
    chaos::FunctionPrompt item{sample_fn(), detail};
    const auto text = chaos::build_prompt(sample_project(), {item}, {});
    CHECK(text.find("Match one demo function to the retail binary, byte-for-byte.") != std::string::npos);
    CHECK(text.find("FUNCTION: func_020009e0   module: arm9   addr: 0x20009e0   size: 120 bytes") != std::string::npos);
    CHECK(text.find("NEAR-MISS DRAFT — INCLUDED BELOW") != std::string::npos);
    CHECK(text.find("DRAFT POLICY") != std::string::npos);
    CHECK(text.find("TARGET DISASSEMBLY (annotated, callees resolved):") != std::string::npos);
    CHECK(text.find("Rules: no ROM") != std::string::npos);
    CHECK(text.find("Matched means byte-identical") != std::string::npos);
    CHECK(text.find("PR POLICY") != std::string::npos);
    CHECK(text.find("gh pr create --draft") != std::string::npos);
    CHECK(text.find("do NOT open another match draft") != std::string::npos);
    CHECK(text.find("do NOT open another progress draft") != std::string::npos);
    CHECK(text.find("Reuse is DRAFT-ONLY") != std::string::npos);
    CHECK(text.find("Never add to a ready PR") != std::string::npos);
    CHECK(text.find("Title MUST start with `match:`") != std::string::npos);
    CHECK(text.find("Title MUST start with `wip:`") != std::string::npos);
    CHECK(text.find("Pull the latest changes, review, and work from there") != std::string::npos);
    CHECK(text.find("Assume all local files are stale") != std::string::npos);
    CHECK(text.find("MATCH_RESULT") != std::string::npos);
    CHECK(text.find("matchProvenance") != std::string::npos);
    CHECK(text.find("WHO vs HOW vs ATTEMPT TREE") != std::string::npos);
    CHECK(text.find("BEFORE YOU FINISH") != std::string::npos);
    CHECK(text.find("EXPERIMENTAL —") == std::string::npos);
    CHECK(text.find("model: \"grok-4.5\"") != std::string::npos);
    CHECK(text.find("reasoning: \"high\"") != std::string::npos);
    CHECK(text.find("harness: \"grok-build\"") != std::string::npos);

    auto second = sample_fn();
    second.name = "func_b";
    second.id = "arm9:0x2";
    const auto multi = chaos::build_prompt(sample_project(), {chaos::FunctionPrompt{sample_fn(), std::nullopt}, chaos::FunctionPrompt{second, std::nullopt}}, {});
    CHECK(multi.starts_with("Match 2 demo functions to the retail binary, byte-for-byte."));
    CHECK(multi.find("for each function, one at a time (verify before moving on)") != std::string::npos);

    chaos::PromptOptions quick;
    quick.quick_addition = "  Prefer 2004/b56; skip 1.2 unless sweeping.  ";
    const auto added = chaos::build_prompt(sample_project(), {chaos::FunctionPrompt{sample_fn(), std::nullopt}}, quick);
    CHECK(added.find("QUICK ADDITION") != std::string::npos);
    auto trimmed = chaos::trim_end_copy(added);
    CHECK(trimmed.ends_with("Prefer 2004/b56; skip 1.2 unless sweeping."));
    chaos::PromptOptions blank;
    blank.quick_addition = "   \n  ";
    CHECK(chaos::build_prompt(sample_project(), {chaos::FunctionPrompt{sample_fn(), std::nullopt}}, blank).find("QUICK ADDITION") == std::string::npos);
}

TEST_CASE("decompiler drafts and overlay elf") {
    TempDir dir;
    const auto dump = dir.path / "0x020009e0.c";
    REQUIRE(chaos::write_text_file(dump, "/* GHIDRA SCAFFOLD */\nint f(void) { return 0; }\n").ok());
    chaos::PromptOptions on;
    on.ghidra_dir = dir.path;
    const auto text = chaos::build_builtin_prompt(sample_project(), {chaos::FunctionPrompt{sample_fn(), std::nullopt}}, on);
    CHECK(text.find("GHIDRA DECOMPILER DRAFT") != std::string::npos);
    CHECK(text.find("int f(void)") != std::string::npos);
    chaos::PromptOptions off;
    off.include_ghidra_draft = false;
    off.ghidra_dir = dir.path;
    const auto hidden = chaos::build_builtin_prompt(sample_project(), {chaos::FunctionPrompt{sample_fn(), std::nullopt}}, off);
    CHECK(hidden.find("GHIDRA DECOMPILER DRAFT") == std::string::npos);
    CHECK(hidden.find("Do NOT call") != std::string::npos);
    CHECK(hidden.find("decompile (Hex-Rays)") != std::string::npos);

    TempDir hexdir;
    REQUIRE(chaos::write_text_file(hexdir.path / "0x020009e0.c", "/* HEXRAYS SCAFFOLD */\nint hx(void) { return 1; }\n").ok());
    chaos::PromptOptions hex;
    hex.hexrays_dir = hexdir.path;
    const auto live = chaos::build_builtin_prompt(sample_project(), {chaos::FunctionPrompt{sample_fn(), std::nullopt}}, hex);
    CHECK(live.find("HEX-RAYS DECOMPILER DRAFT") != std::string::npos);
    CHECK(live.find("int hx(void)") != std::string::npos);
    CHECK(live.find("LIVE HEX-RAYS C") != std::string::npos);
    CHECK(live.find("NOT IDA disassembly") != std::string::npos);
    CHECK(live.find("force_recompile") != std::string::npos);
    CHECK(live.find("Hex-Rays is a helper, not the matcher") != std::string::npos);
    CHECK(live.find("idb_list() empty is NORMAL") != std::string::npos);
    CHECK(live.find("HEX-RAYS FOR THIS FUNCTION") != std::string::npos);
    CHECK(live.find("extracted/arm9_dec.bin") != std::string::npos);
    CHECK(live.find("Do NOT write IDA / Hex-Rays / MCP") != std::string::npos);

    CHECK(chaos::overlay_index("ov001") == 1);
    CHECK(chaos::overlay_index("ov29") == 29);
    CHECK(chaos::overlay_index("overlay9_3") == 3);
    CHECK_FALSE(chaos::overlay_index("arm9").has_value());
    const auto arm9 = chaos::ida_bin_candidates("arm9");
    CHECK(std::find(arm9.begin(), arm9.end(), "extracted/arm9_dec.bin") != arm9.end());
    const auto ov = chaos::ida_bin_candidates("ov005");
    CHECK(std::find(ov.begin(), ov.end(), "extracted/ida/ov005.elf") != ov.end());
    CHECK(std::find(ov.begin(), ov.end(), "extracted/dsd/arm9_overlays/ov005.bin") != ov.end());
    CHECK(chaos::parse_overlay_base("overlays:\n  - id: 5\n    base_address: 34340544\n", 5) == 0x020bfec0U);

    const std::uint8_t payload[] = {0x00, 0x00, 0xa0, 0xe1};
    const auto elf = dir.path / "ov.bin.elf";
    REQUIRE(chaos::write_arm_le_elf(payload, 0x020bfec0U, elf).ok());
    auto bytes = chaos::read_binary_file(elf);
    REQUIRE(bytes.ok());
    CHECK(bytes.value()[0] == 0x7F);
    CHECK(bytes.value()[1] == 'E');
    CHECK(bytes.value()[4] == 1);
    CHECK(bytes.value()[5] == 1);
    CHECK(bytes.value()[18] == 40);
    CHECK(bytes.value()[19] == 0);
    CHECK(bytes.value()[0x1000] == 0x00);
    CHECK(bytes.value()[0x1003] == 0xe1);

    TempDir repo;
    const auto overlays = repo.path / "extracted" / "dsd" / "arm9_overlays";
    std::filesystem::create_directories(overlays);
    REQUIRE(chaos::write_text_file(overlays / "overlays.yaml", "overlays:\n  - id: 5\n    base_address: 34340544\n").ok());
    REQUIRE(chaos::write_binary_file(overlays / "ov005.bin", payload).ok());
    auto function = sample_fn();
    function.module = "ov005";
    function.addr = 0x020c16e4ULL;
    function.id = "ov005:0x020c16e4";
    chaos::PromptOptions local;
    local.local_repo = repo.path;
    const auto overlay = chaos::build_builtin_prompt(sample_project(), {chaos::FunctionPrompt{function, std::nullopt}}, local);
    CHECK(overlay.find("image_base=0x020bfec0") != std::string::npos);
    CHECK(overlay.find("file_offset=0x1824") != std::string::npos);
    CHECK(overlay.find("idb_open THIS FILE:") != std::string::npos);
    CHECK(overlay.find("ov005.elf") != std::string::npos);
    CHECK(overlay.find("RAW overlay .bin") != std::string::npos);
    CHECK(std::filesystem::is_regular_file(repo.path / "extracted" / "ida" / "ov005.elf"));
    CHECK((overlay.find("WRONG ISA") != std::string::npos || overlay.find("WRONG processor") != std::string::npos));
}

TEST_CASE("cpp migrate prompt names the runbook") {
    chaos::ProjectConfig project;
    project.name = "sm64ds-decomp";
    project.github = "https://github.com/tangosdev/sm64ds-decomp";
    project.verify_command = "python tools/match.py --func {name} --addr 0x{addrHex} --size 0x{sizeHex} --module {module} --version 2004/b56";
    chaos::ChaosFunction function;
    function.id = "arm9:0x2000000";
    function.module = "arm9";
    function.name = "_ZN4cstd6strlenEPKc";
    function.addr = 0x02000000ULL;
    function.size = 0x20;
    function.matched = true;
    function.src_path = "src/_ZN4cstd6strlenEPKc.c";
    chaos::PromptOptions opts;
    opts.cpp_migrate_phase = chaos::CppMigratePhase::Phase1SdkNamespaces;
    const auto text = chaos::build_cpp_migrate_prompt(project, {chaos::FunctionPrompt{function, std::nullopt}}, opts);
    CHECK(text.find("runbook-type-reconstruction.md") != std::string::npos);
    CHECK(text.find("plan-cpp-language-mode.md") != std::string::npos);
    CHECK(text.find("PHASE 1") != std::string::npos);
    CHECK(text.find("layout-free") != std::string::npos);
    CHECK(text.find("idiomatic") != std::string::npos);
    const bool names_bytes = text.find("byte-match") != std::string::npos || text.find("byte-identical") != std::string::npos ||
                             text.find("byte-matches") != std::string::npos;
    CHECK(names_bytes);
    CHECK(text.find("_ZN4cstd6strlenEPKc") != std::string::npos);
    CHECK(text.find("namespace GX") != std::string::npos);
    CHECK(text.find("2004/b56") != std::string::npos);
}

TEST_CASE("local chaosviewer config overrides the atlas pin") {
    TempDir dir;
    std::filesystem::create_directories(dir.path / "tools");
    auto project = sample_project();
    project.compiler = "mwccarm 1.2/sp2p3. Flags (C): -O4,p";
    project.verify_command =
        "python tools/match.py --c yourfile.c --func {name} --addr 0x{addrHex} --size 0x{sizeHex} --module {module} --version 1.2/sp2p3";
    REQUIRE(chaos::write_text_file(dir.path / "tools" / "chaosviewer.config.json",
                                   "{\n"
                                   "  \"name\": \"demo\",\n"
                                   "  \"github\": \"https://github.com/you/demo\",\n"
                                   "  \"compiler\": \"mwccarm 2004/b56. Flags (C): -O4,p\",\n"
                                   "  \"verifyCommand\": \"python tools/match.py --c yourfile.c --func {name} --addr 0x{addrHex} --size 0x{sizeHex} --module {module} --version 2004/b56\"\n"
                                   "}\n")
                .ok());
    chaos::PromptOptions opts;
    opts.local_repo = dir.path;
    const auto text = chaos::build_prompt(project, {chaos::FunctionPrompt{sample_fn(), std::nullopt}}, opts);
    CHECK(text.find("COMPILER: mwccarm 2004/b56") != std::string::npos);
    CHECK(text.find("COMPILER: mwccarm 1.2/sp2p3") == std::string::npos);
    CHECK(text.find("--version 2004/b56") != std::string::npos);
    CHECK(text.find("--version 1.2/sp2p3") == std::string::npos);
}
