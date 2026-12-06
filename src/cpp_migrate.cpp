#include "chaos/cpp_migrate.hpp"

#include "chaos/langmode.hpp"
#include "chaos/util.hpp"

namespace chaos {
namespace {

std::string header(std::string_view name, std::size_t count, CppMigratePhase phase, const PromptOptions& options) {
    std::vector<std::string> lines;
    if (count == 1) {
        lines.push_back("Migrate one already-matched " + std::string(name) + " function to idiomatic readable C++.");
    } else {
        lines.push_back("Migrate " + std::to_string(count) + " already-matched " + std::string(name) + " functions to idiomatic readable C++.");
    }
    lines.emplace_back();
    lines.emplace_back("======================================================================");
    lines.emplace_back("TASK — C++ LANGUAGE-MODE / READABLE REMAKE (NOT fresh matching)");
    lines.emplace_back("======================================================================");
    lines.emplace_back("The bytes are already correct (or nearly). The source *description* is wrong:");
    lines.emplace_back("hand-spelled mangled symbols, `int *self`, flat C for C++ names. Your job:");
    lines.emplace_back("rewrite to **real C++** the compiler mangles for you, while **keeping");
    lines.emplace_back("byte-identical** output under the project's pinned mwccarm.");
    lines.emplace_back();
    lines.emplace_back("Discord / maintainer guidance (do all of this):");
    lines.emplace_back("  1. **Review the runbook** before editing.");
    lines.emplace_back("  2. Write **idiomatic, readable C++** that still **byte-matches** the retail ROM.");
    lines.emplace_back("  3. Prefer **Phase 1** work when starting (smallest blast radius).");
    lines.emplace_back();
    lines.emplace_back("======================================================================");
    lines.emplace_back("REQUIRED READING (in the decomp checkout — open these files)");
    lines.emplace_back("======================================================================");
    lines.emplace_back("  • notes/runbook-type-reconstruction.md");
    lines.emplace_back("      Ladder (rung 0→3), safety model (offset/name/type), procedure, dead ends.");
    lines.emplace_back("  • notes/plan-cpp-language-mode.md");
    lines.emplace_back("      Phased backlog. Phase 0 done. Phase 1 = SDK namespaces (layout-free).");
    lines.emplace_back("  • notes/cpp-naming-guide.md  (mangling / naming conventions)");
    lines.emplace_back("  • CONTRIBUTING.md / notes/rom-build.md  (toolchain + ROM setup if cold)");
    lines.emplace_back();
    lines.push_back(std::string("ACTIVE PHASE EMPHASIS: ") + cpp_migrate_phase_label(phase));
    if (phase == CppMigratePhase::Phase1SdkNamespaces) {
        lines.emplace_back();
        lines.emplace_back("PHASE 1 — what it is (plan-cpp-language-mode.md § Phase 1)");
        lines.emplace_back("  • Population: mangled prefixes with **no** include/<Name>.h **and** no ctor/dtor → treated as **namespaces** (not classes).");
        lines.emplace_back("  • `langmode_audit.py` labels these **layout-free**. Do not widen by eye.");
        lines.emplace_back("  • Zero layout risk: no `this`, no vtable, no struct, no includers.");
        lines.emplace_back("  • Migration shape (body often unchanged):");
        lines.emplace_back("```cpp");
        lines.emplace_back("//cpp");
        lines.emplace_back("// @symbol _ZN2GX10EndLoadTexEv");
        lines.emplace_back("namespace GX { void EndLoadTex() { /* body unchanged */ } }");
        lines.emplace_back("```");
        lines.emplace_back("  • Work list: `python3 tools/langmode_audit.py --list layout-free`");
        lines.emplace_back("  • Goal of Phase 1: prove audit → migrate → byte-verify → re-bank at smallest blast radius (~12% of backlog historically).");
    } else {
        lines.emplace_back();
        lines.emplace_back("GENERAL: class-at-a-time vertical slices (rung 0/2 → 3 with real header). Prefer plain methods before blocked destructor work. See plan § Phase 3 vs 2.");
    }
    lines.emplace_back();
    lines.emplace_back("======================================================================");
    lines.emplace_back("HARD RULES");
    lines.emplace_back("======================================================================");
    lines.emplace_back("  • Byte gate is the only verdict. match.py for iteration; build_pin.verify / rombuild + eligible.py bracket for real land.");
    lines.emplace_back("  • Rename freely; treat every retype as codegen-affecting until measured.");
    lines.emplace_back("  • A commit may rewrite a file OR move it, never both (attribution).");
    lines.emplace_back("  • Do not invent headers / widen layout-free by eye. Trust langmode_audit.");
    lines.emplace_back("  • Dead ends (runbook §7): by-value class params; polymorphic dtor as key function — do not force them.");
    lines.emplace_back("  • Keep `// @symbol <mangled>` so delinks/attribution stay wired.");
    if (options.local_repo) {
        lines.emplace_back();
        lines.push_back("LOCAL DECOMP: " + path_to_utf8(*options.local_repo) + "  — work only inside this tree.");
    }
    return join_strings(lines, "\n");
}

std::vector<std::string> candidate_src_paths(const ChaosFunction& function) {
    std::vector<std::string> paths;
    if (function.src_path) {
        paths.push_back(*function.src_path);
    }
    if (starts_with(function.name, "_Z")) {
        paths.push_back("src/" + function.name + ".c");
        paths.push_back("src/" + function.name + ".cpp");
    }
    if (const auto symbol = symbol_from_src_path(function.src_path.value_or(""))) {
        paths.push_back("src/" + *symbol + ".c");
        paths.push_back("src/" + *symbol + ".cpp");
    }
    return paths;
}

std::string function_section(const ProjectConfig& project, const ChaosFunction& function, const PromptOptions& options) {
    std::vector<std::string> lines;
    lines.push_back(std::string(70, '='));
    lines.push_back("FUNCTION: " + function.name + "   module: " + function.module + "   addr: 0x" + format_hex(function.addr) + "   size: " +
                    format_u64(function.size) + " bytes   matched: " + (function.matched ? "true" : "false"));
    lines.push_back("atlas id: " + function.id);
    if (function.src_path) {
        lines.push_back("src_path (atlas): " + *function.src_path);
    }
    if (function.author) {
        lines.push_back("matched by: " + *function.author);
    }
    std::optional<std::string> body;
    std::string body_label;
    if (options.local_repo) {
        for (const auto& relative : candidate_src_paths(function)) {
            if (auto text = read_src(*options.local_repo, relative)) {
                body = std::move(text);
                body_label = relative;
                break;
            }
        }
    }
    lines.emplace_back();
    if (body) {
        lines.push_back("CURRENT SOURCE — " + body_label + "  (rewrite in place toward real C++)");
        lines.emplace_back("```c");
        lines.push_back(*body);
        lines.emplace_back("```");
    } else {
        lines.emplace_back("CURRENT SOURCE: not found under local_repo. Open the file for this symbol (usually src/<mangled>.c or .cpp) and attach it yourself.");
    }
    lines.emplace_back();
    if (project.verify_command) {
        lines.emplace_back("VERIFY after every rewrite (must still MATCH):");
        lines.push_back("  " + fill_template(*project.verify_command, project, function));
    } else {
        lines.emplace_back("VERIFY:");
        lines.push_back("  python tools/match.py --c <yourfile> --func " + function.name + " --addr 0x" + format_hex(function.addr) + " --size 0x" +
                        format_hex(function.size) + " --module " + function.module + " --version 2004/b56");
    }
    lines.emplace_back("Then: build_pin.verify for the pin the build honours; eligible.py bracket if you touched a shared header (Phase 1 usually does not).");
    lines.emplace_back();
    lines.emplace_back("TARGET SHAPE (Phase 1 / namespace exemplar — adapt names):");
    lines.emplace_back("```cpp");
    lines.emplace_back("//cpp");
    lines.push_back("// @symbol " + function.name);
    lines.emplace_back("// Prefer: namespace Ns { void Fn(...) { ... } }  or  Class::Method()");
    lines.emplace_back("// so mwccarm mangles the symbol — do NOT hand-spell _ZN… in the definition.");
    lines.emplace_back("```");
    return join_strings(lines, "\n");
}

std::string footer(const ProjectConfig& project, std::size_t count, CppMigratePhase phase, const PromptOptions& options) {
    const char* each = count > 1 ? "each function" : "the function";
    std::vector<std::string> lines = {
        "======================================================================",
        "PROCEDURE (from the runbook — abbreviated)",
        "======================================================================",
        std::string("1. Confirm scope: ") + each + " is on the Phase list (`langmode_audit.py`).",
        "2. Read the runbook ladder (rung 2 unmigrated → rung 3 migrated).",
        "3. Rewrite the TU: real namespace/class method; keep // @symbol; //cpp first line if needed.",
        "4. Byte-verify until MATCH under the pin (2004/b56 for sm64ds).",
        "5. Do not leave hand-spelled _ZN… definitions if the compiler can mangle them.",
        "6. PR: note compiler version + address; one logical migration slice.",
        "",
        std::string("Phase emphasis remains: ") + cpp_migrate_phase_label(phase) + ".",
        "",
        "Pull latest, review remote tip, work from there. Assume local files may be stale.",
    };
    if (project.rules) {
        lines.emplace_back();
        lines.push_back("Rules: " + *project.rules);
    }
    if (options.claims_session || project.claims_api) {
        lines.emplace_back();
        lines.emplace_back("Claims: for multi-person work still coordinate via CLAIMS.md / claims API if you touch ranges others own — migration is usually same-author cleanup.");
    }
    lines.emplace_back();
    lines.emplace_back("Refuse to claim \"done\" without verify MATCH (byte-identical).");
    return join_strings(lines, "\n");
}

}  // namespace

std::string build_cpp_migrate_prompt(const ProjectConfig& project, const std::vector<FunctionPrompt>& functions, const PromptOptions& options) {
    const ProjectConfig resolved = ProjectConfig::resolve_for_prompt(project, options.local_repo ? &*options.local_repo : nullptr);
    const CppMigratePhase phase = options.cpp_migrate_phase.value_or(CppMigratePhase::Phase1SdkNamespaces);
    const std::size_t count = functions.empty() ? 1 : functions.size();
    const std::string name = resolved.name.empty() ? "decomp" : resolved.name;
    std::vector<std::string> parts;
    parts.push_back(header(name, count, phase, options));
    for (const auto& item : functions) {
        parts.push_back(function_section(resolved, item.function, options));
    }
    parts.push_back(footer(resolved, count, phase, options));
    return join_strings(parts, "\n\n");
}

}  // namespace chaos
