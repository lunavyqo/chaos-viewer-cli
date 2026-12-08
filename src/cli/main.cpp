#include "chaos/attempts.hpp"
#include "chaos/claims.hpp"
#include "chaos/clipboard.hpp"
#include "chaos/conventions.hpp"
#include "chaos/cpp_migrate.hpp"
#include "chaos/generate.hpp"
#include "chaos/http.hpp"
#include "chaos/langmode.hpp"
#include "chaos/load.hpp"
#include "chaos/prioritize.hpp"
#include "chaos/projects.hpp"
#include "chaos/prompt.hpp"
#include "chaos/templates.hpp"
#include "chaos/tui.hpp"
#include "chaos/util.hpp"

#include <CLI/CLI.hpp>
#include <fmt/core.h>

#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shellapi.h>
#include <windows.h>
#endif

namespace {

#ifdef _WIN32
std::vector<std::string> utf8_command_line() {
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> args;
    if (wide == nullptr) {
        return args;
    }
    for (int index = 0; index < count; ++index) {
        const auto needed = WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, nullptr, 0, nullptr, nullptr);
        if (needed <= 1) {
            args.emplace_back();
            continue;
        }
        std::string text(static_cast<std::size_t>(needed), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, text.data(), needed, nullptr, nullptr);
        text.resize(static_cast<std::size_t>(needed - 1));
        args.push_back(std::move(text));
    }
    LocalFree(wide);
    return args;
}
#endif

const std::string* ptr_if(const std::string& text) { return text.empty() ? nullptr : &text; }

void enable_parent_options(CLI::App* command) {
    for (auto* sub : command->get_subcommands({})) {
        sub->fallthrough();
        enable_parent_options(sub);
    }
}

std::optional<std::filesystem::path> existing_dir(const char* env_key, const char* fallback) {
    if (const auto value = chaos::product_env(env_key)) {
        const auto path = chaos::path_from_utf8(chaos::trim_copy(*value));
        std::error_code error;
        if (std::filesystem::is_directory(path, error)) {
            return path;
        }
    }
    const auto local = chaos::path_from_utf8(fallback);
    std::error_code error;
    if (std::filesystem::is_directory(local, error)) {
        return local;
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> default_local_repo() {
    if (const auto value = chaos::product_env("LOCAL_REPO")) {
        const auto path = chaos::path_from_utf8(chaos::trim_copy(*value));
        std::error_code error;
        if (std::filesystem::is_directory(path, error)) {
            return path;
        }
    }
    const auto cwd = chaos::path_from_utf8(".");
    std::error_code error;
    if (std::filesystem::is_regular_file(cwd / "nearmiss" / "db.jsonl", error) || std::filesystem::is_regular_file(cwd / "tools" / "match.py", error)) {
        return cwd;
    }
    return std::nullopt;
}

void print_fn_line(const chaos::ChaosFunction& function, const std::unordered_map<std::string, std::string>& locked) {
    const char* flag = "U";
    if (function.matched) {
        flag = "M";
    } else if (locked.find(function.id) != locked.end()) {
        flag = "L";
    } else if (function.div) {
        flag = "N";
    }
    fmt::print("[{}] {:<40}  {:>10}  0x{:08x}  {:>6}B  {}\n", flag, function.name, function.module, function.addr, function.size, function.id);
}

struct AtlasArgs {
    std::string input;
    std::string repo;
    std::string branch;
};

chaos::Result<AtlasArgs> resolve_atlas(const std::string& project, const std::string& input, const std::string& repo, const std::string& branch) {
    if (!project.empty()) {
        const auto store = chaos::ProjectStore::load();
        const auto* profile = store.get(project);
        if (profile == nullptr) {
            return chaos::Result<AtlasArgs>::failure("unknown project '" + project + "' (lagoon projects list)");
        }
        AtlasArgs args;
        const bool github = profile->source.find("github.com/") != std::string::npos && profile->source.find("raw.githubusercontent.com") == std::string::npos &&
                            !chaos::ends_with(profile->source, ".json");
        if (github) {
            args.repo = profile->source;
            args.branch = profile->branch.value_or(branch);
        } else {
            args.input = profile->source;
        }
        return args;
    }
    return AtlasArgs{input, repo, branch};
}

chaos::Result<std::pair<chaos::ChaosDb, chaos::DataSource>> load_db(const chaos::HttpClient& client, const AtlasArgs& args) {
    chaos::LoadRequest request;
    request.input = ptr_if(args.input);
    request.repo = ptr_if(args.repo);
    request.branch = ptr_if(args.branch);
    return chaos::load_lagoon_db(client, request);
}

chaos::Result<std::string> resolve_claims_api(const chaos::HttpClient& client, const AtlasArgs& args, const std::string& api_flag) {
    if (!api_flag.empty()) {
        return api_flag;
    }
    auto loaded = load_db(client, args);
    if (!loaded) {
        return chaos::Result<std::string>::failure(loaded.message());
    }
    if (loaded.value().first.project && loaded.value().first.project->claims_api && !loaded.value().first.project->claims_api->empty()) {
        return *loaded.value().first.project->claims_api;
    }
    return chaos::Result<std::string>::failure("no claimsApi in project config; pass --api https://host/api/claims or publish project.claimsApi in lagoon-db.json");
}

chaos::Result<chaos::ClaimsSession> require_session() {
    if (auto session = chaos::ClaimsSession::from_env()) {
        return *session;
    }
    return chaos::Result<chaos::ClaimsSession>::failure(
        "set LAGOON_CLAIMS_API_KEY (or LAGOON_CLAIMS_SESSION / LAGOON_CLAIMS_KEY) and optionally LAGOON_CLAIMS_HANDLE");
}

int fail(const std::string& message) {
    fmt::print(stderr, "{}\n", message);
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    CLI::App app{"Lagoon — decomp progress atlas in the terminal"};
    app.set_version_flag("--version", std::string(LAGOON_VERSION));
    std::string input;
    std::string repo;
    std::string branch;
    std::string project;
    if (const auto env = chaos::product_env("PROJECT")) {
        project = *env;
    }
    app.add_option("-i,--input", input, "Local path or raw URL to lagoon-db.json");
    app.add_option("--repo", repo, "GitHub repo URL to discover lagoon-db.json");
    app.add_option("--branch", branch, "Branch override for --repo discovery");
    app.add_option("--project", project, "Saved project profile id")->envname("LAGOON_PROJECT");

    auto* tui = app.add_subcommand("tui", "Open the interactive TUI (default)");
    auto* stats = app.add_subcommand("stats", "Print match stats");
    auto* list = app.add_subcommand("list", "List functions");
    std::string priority;
    int limit = 25;
    list->add_option("--priority", priority, "nearly | scaffolded | biggest | smallest | cpp-phase1");
    list->add_option("--limit", limit, "Maximum rows")->default_val(25);

    auto* generate = app.add_subcommand("generate", "Build lagoon-db.json from functions.txt and data.txt");
    std::string generate_asm;
    std::string generate_out;
    std::string generate_name;
    std::string generate_github;
    std::string generate_read_first;
    std::string generate_rules;
    std::string generate_verify;
    generate->add_option("--asm", generate_asm, "Directory of disassembly lists")->required();
    generate->add_option("-o,--out", generate_out, "Output path");
    generate->add_option("--name", generate_name, "Project name");
    generate->add_option("--github", generate_github, "Project URL");
    generate->add_option("--read-first", generate_read_first, "project.readFirst");
    generate->add_option("--rules", generate_rules, "project.rules");
    generate->add_option("--verify", generate_verify, "project.verifyCommand");

    auto* prompt = app.add_subcommand("prompt", "Build a matching prompt for a function id");
    std::string prompt_id;
    std::string template_id;
    std::string out_path;
    bool copy = false;
    bool no_drafts = false;
    bool no_ghidra = false;
    std::string ghidra_dir;
    std::string hexrays_dir;
    std::string append;
    std::string cpp_phase;
    prompt->add_option("--id", prompt_id, "Function id")->required();
    prompt->add_option("--template", template_id, "Template id");
    prompt->add_option("--out", out_path, "Write prompt to a file");
    prompt->add_flag("--copy", copy, "Also copy to the clipboard");
    prompt->add_flag("--no-drafts", no_drafts, "Do not attach near-miss drafts");
    prompt->add_flag("--no-ghidra", no_ghidra, "Do not attach decompiler drafts");
    prompt->add_option("--ghidra-dir", ghidra_dir, "Directory of Ghidra dumps");
    prompt->add_option("--hexrays-dir", hexrays_dir, "Directory of Hex-Rays dumps");
    prompt->add_option("-A,--append,--quick-addition", append, "Append free text to the prompt");
    prompt->add_option("--cpp-phase", cpp_phase, "phase1 | general for lagoon-cpp-migrate");

    auto* templates = app.add_subcommand("templates", "List and manage prompt templates");
    auto* templates_list = templates->add_subcommand("list", "List templates");
    auto* templates_dir = templates->add_subcommand("dir", "Show template paths");
    auto* templates_default = templates->add_subcommand("default", "Show or set the default template");
    std::string default_template;
    templates_default->add_option("id", default_template, "Template id");
    auto* templates_new = templates->add_subcommand("new", "Create a template from the Lagoon stock prompt");
    std::string new_id;
    std::string new_name;
    bool no_edit = false;
    templates_new->add_option("id", new_id, "Template id")->required();
    templates_new->add_option("--name", new_name, "Display name");
    templates_new->add_flag("--no-edit", no_edit, "Do not open an editor");
    auto* templates_edit = templates->add_subcommand("edit", "Open a user template in $EDITOR");
    std::string edit_id;
    templates_edit->add_option("id", edit_id, "Template id");
    templates->require_subcommand(1);

    auto* projects = app.add_subcommand("projects", "Saved project profiles");
    auto* projects_list = projects->add_subcommand("list", "List saved projects");
    auto* projects_dir = projects->add_subcommand("dir", "Show projects.toml");
    auto* projects_add = projects->add_subcommand("add", "Add or update a project");
    std::string add_id;
    std::string add_source;
    std::string add_name;
    std::string add_branch;
    std::string add_convention = "default";
    std::string add_local;
    bool use_now = false;
    projects_add->add_option("id", add_id, "Profile id")->required();
    projects_add->add_option("--source", add_source, "Path, raw JSON URL, or GitHub repo URL")->required();
    projects_add->add_option("--name", add_name, "Display name");
    projects_add->add_option("--branch", add_branch, "Branch for GitHub discovery");
    projects_add->add_option("--convention", add_convention, "default | experimental")->default_val("default");
    projects_add->add_option("--local-repo", add_local, "Local decomp checkout");
    projects_add->add_flag("--use", use_now, "Mark as the active project");
    auto* projects_remove = projects->add_subcommand("remove", "Remove a saved project");
    std::string remove_id;
    projects_remove->add_option("id", remove_id, "Profile id")->required();
    auto* projects_use = projects->add_subcommand("use", "Set the active project");
    std::string use_id;
    projects_use->add_option("id", use_id, "Profile id")->required();
    auto* projects_convention = projects->add_subcommand("convention", "Set a profile convention");
    std::string convention_id;
    std::string convention_name;
    projects_convention->add_option("id", convention_id, "Profile id")->required();
    projects_convention->add_option("convention", convention_name, "default | experimental")->required();
    auto* projects_local = projects->add_subcommand("local-repo", "Set or clear the local decomp path");
    std::string local_id;
    std::string local_path;
    projects_local->add_option("id", local_id, "Profile id")->required();
    projects_local->add_option("path", local_path, "Path, or - to clear");
    projects->require_subcommand(1);

    auto* claims = app.add_subcommand("claims", "Talk to the project claims coordinator");
    auto* claims_list = claims->add_subcommand("list", "List active locks");
    std::string list_api;
    claims_list->add_option("--api", list_api, "Override claimsApi");
    auto* claims_instructions = claims->add_subcommand("instructions", "Print coordinator instructions");
    std::string instructions_api;
    claims_instructions->add_option("--api", instructions_api, "Override claimsApi");
    auto* claims_lock = claims->add_subcommand("try-lock", "Acquire a lock");
    std::string lock_module;
    std::string lock_start;
    std::string lock_end;
    std::string lock_note;
    std::string lock_api;
    claims_lock->add_option("--module", lock_module, "Module")->required();
    claims_lock->add_option("--start", lock_start, "Start address")->required();
    claims_lock->add_option("--end", lock_end, "End address")->required();
    claims_lock->add_option("--note", lock_note, "Note");
    claims_lock->add_option("--api", lock_api, "Override claimsApi");
    auto* claims_renew = claims->add_subcommand("renew", "Renew a claim");
    std::string renew_id;
    std::string renew_api;
    claims_renew->add_option("--id", renew_id, "Claim id")->required();
    claims_renew->add_option("--api", renew_api, "Override claimsApi");
    auto* claims_release = claims->add_subcommand("release", "Release a claim");
    std::string release_id;
    std::string release_api;
    claims_release->add_option("--id", release_id, "Claim id")->required();
    claims_release->add_option("--api", release_api, "Override claimsApi");
    auto* claims_exchange = claims->add_subcommand("github-exchange", "Exchange a GitHub token for a session");
    std::string github_token;
    std::string exchange_api;
    claims_exchange->add_option("--github-token", github_token, "GitHub access token")->required();
    claims_exchange->add_option("--api", exchange_api, "claimsApi base URL")->required();
    claims->require_subcommand(1);

    enable_parent_options(&app);

    try {
#ifdef _WIN32
        (void)argc;
        (void)argv;
        auto args = utf8_command_line();
        std::vector<char*> pointers;
        pointers.reserve(args.size());
        for (auto& arg : args) {
            pointers.push_back(arg.data());
        }
        app.parse(static_cast<int>(pointers.size()), pointers.data());
#else
        app.parse(argc, argv);
#endif
    } catch (const CLI::ParseError& error) {
        const auto code = app.exit(error);
        return code == 0 ? 0 : 2;
    }

    try {
        auto http = chaos::build_client();
        if (!http) {
            return fail(http.message());
        }
        const auto client = std::move(http.value());
        if (tui->parsed() || app.get_subcommands([](const CLI::App* sub) { return sub->parsed(); }).empty()) {
            return chaos::run_tui(ptr_if(input), ptr_if(repo), ptr_if(branch), ptr_if(project));
        }
        if (generate->parsed()) {
            chaos::GenerateOptions options;
            options.asm_dir = chaos::path_from_utf8(generate_asm);
            options.name = generate_name;
            options.github = generate_github;
            if (!generate_read_first.empty()) {
                options.read_first = generate_read_first;
            }
            if (!generate_rules.empty()) {
                options.rules = generate_rules;
            }
            if (!generate_verify.empty()) {
                options.verify_command = generate_verify;
            }
            auto generated = chaos::generate_lagoon_db(options);
            if (!generated) {
                return fail(generated.message());
            }
            const auto out = generate_out.empty() ? chaos::default_atlas_path(options.asm_dir) : chaos::path_from_utf8(generate_out);
            if (out.has_parent_path() && !out.parent_path().empty()) {
                std::error_code error;
                std::filesystem::create_directories(out.parent_path(), error);
                if (error) {
                    return fail("cannot create " + chaos::path_to_utf8(out.parent_path()));
                }
            }
            auto written = chaos::write_text_file(out, generated.value().json);
            if (!written) {
                return fail(written.message());
            }
            fmt::print("functions:      {}\n", generated.value().functions);
            fmt::print("function bytes: {}\n", generated.value().function_bytes);
            fmt::print("data:           {}\n", generated.value().data);
            fmt::print("data bytes:     {}\n", generated.value().data_bytes);
            fmt::print("modules:        {}\n", generated.value().modules);
            fmt::print("wrote {}\n", chaos::path_to_utf8(out));
            return 0;
        }
        auto atlas = resolve_atlas(project, input, repo, branch);
        if ((stats->parsed() || list->parsed() || prompt->parsed()) && !atlas) {
            return fail(atlas.message());
        }
        if (stats->parsed()) {
            auto loaded = load_db(client, atlas.value());
            if (!loaded) {
                return fail(loaded.message());
            }
            const auto& db = loaded.value().first;
            fmt::print("source:          {}\n", loaded.value().second.display());
            fmt::print("project:         {}\n", db.project_name());
            fmt::print("generatedAt:     {}\n", db.generated_at);
            fmt::print("functions:       {} / {} ({}%)\n", db.stats.matched_functions, db.stats.total_functions,
                       chaos::format_pct(db.stats.matched_functions, db.stats.total_functions));
            fmt::print("bytes:           {} / {} ({}%)\n", db.stats.matched_bytes, db.stats.total_bytes,
                       chaos::format_pct(db.stats.matched_bytes, db.stats.total_bytes));
            fmt::print("modules:         {}\n", db.stats.module_count);
            std::uint64_t data_bytes = 0;
            for (const auto& symbol : db.data) {
                data_bytes += symbol.size;
            }
            fmt::print("functions array: {}\n", db.functions.size());
            fmt::print("data:            {} ({} bytes)\n", db.data.size(), data_bytes);
            if (db.project && db.project->claims_api) {
                fmt::print("claimsApi:       {}\n", *db.project->claims_api);
            } else {
                fmt::print("claimsApi:       (none — CLAIMS.md only if present)\n");
            }
            return 0;
        }
        if (list->parsed()) {
            if (limit < 0) {
                return fail("--limit must be zero or positive");
            }
            auto loaded = load_db(client, atlas.value());
            if (!loaded) {
                return fail(loaded.message());
            }
            const auto& db = loaded.value().first;
            const std::string* api = db.project && db.project->claims_api ? &*db.project->claims_api : nullptr;
            const std::string* github = db.project && !db.project->github.empty() ? &db.project->github : nullptr;
            std::vector<chaos::Claim> claim_rows;
            auto claims_loaded = chaos::load_claims(client, api, github);
            if (claims_loaded) {
                claim_rows = std::move(claims_loaded.value().first);
            }
            const auto locked = chaos::merge_locked_map(db.functions, claim_rows);
            const std::string mode = chaos::ascii_lower(priority);
            std::vector<const chaos::ChaosFunction*> rows;
            if (mode == "cpp-phase1" || mode == "phase1" || mode == "layout-free" || mode == "cpp1" || mode == "sdk" || mode == "cpp-migrate") {
                auto repo_path = default_local_repo();
                if (!repo_path) {
                    return fail("cpp-phase1 / layout-free needs a local decomp (LAGOON_LOCAL_REPO or cwd with tools/langmode_audit.py)");
                }
                auto symbols = chaos::phase1_symbol_set(*repo_path);
                if (!symbols) {
                    return fail(symbols.message());
                }
                rows = chaos::priority_rows_cpp_phase1(db.functions, locked, symbols.value());
            } else if (!mode.empty()) {
                auto parsed = chaos::parse_priority_mode(mode);
                if (!parsed) {
                    return fail("unknown priority mode: " + priority);
                }
                rows = chaos::priority_rows(db.functions, locked, *parsed);
            } else {
                for (const auto& function : db.functions) {
                    if (!function.matched) {
                        rows.push_back(&function);
                    }
                }
            }
            int shown = 0;
            for (const auto* function : rows) {
                if (shown >= limit) {
                    break;
                }
                print_fn_line(*function, locked);
                ++shown;
            }
            return 0;
        }
        if (prompt->parsed()) {
            auto loaded = load_db(client, atlas.value());
            if (!loaded) {
                return fail(loaded.message());
            }
            const auto& db = loaded.value().first;
            const auto* function = db.find_by_id(prompt_id);
            if (function == nullptr) {
                return fail("function id not found: " + prompt_id);
            }
            chaos::DetailCache cache(chaos::details_base_from_source(loaded.value().second));
            chaos::FunctionPrompt item;
            item.function = *function;
            auto detail = cache.load_function(client, function->module, function->name);
            if (detail && detail.value()) {
                item.detail = std::move(*detail.value());
            }
            auto store = chaos::TemplateStore::load();
            const std::string raw_id = template_id.empty() ? store.default_id() : template_id;
            const std::string id(chaos::canonical_template_id(raw_id));
            chaos::PromptOptions opts;
            opts.claims_session = chaos::ClaimsSession::from_env();
            opts.include_near_miss_draft = !no_drafts;
            opts.include_ghidra_draft = !no_ghidra;
            if (!ghidra_dir.empty()) {
                opts.ghidra_dir = chaos::path_from_utf8(ghidra_dir);
            } else {
                opts.ghidra_dir = existing_dir("GHIDRA_DIR", "ghidra_out");
            }
            if (!hexrays_dir.empty()) {
                opts.hexrays_dir = chaos::path_from_utf8(hexrays_dir);
            } else {
                opts.hexrays_dir = existing_dir("HEXRAYS_DIR", "hexrays_out");
            }
            opts.local_repo = default_local_repo();
            opts.provenance_model = store.provenance_model();
            opts.provenance_reasoning = store.provenance_reasoning();
            opts.provenance_harness = store.provenance_harness();
            if (!chaos::trim_copy(append).empty()) {
                opts.quick_addition = chaos::trim_copy(append);
            }
            if (id == chaos::cpp_migrate_id) {
                if (cpp_phase.empty()) {
                    opts.cpp_migrate_phase = chaos::CppMigratePhase::Phase1SdkNamespaces;
                } else if (const auto phase = chaos::parse_cpp_migrate_phase(cpp_phase)) {
                    opts.cpp_migrate_phase = *phase;
                } else {
                    return fail("unknown cpp phase '" + cpp_phase + "' (phase1 | general)");
                }
            }
            auto text = store.render(id, db.project.value_or(chaos::ProjectConfig{}), {item}, opts);
            if (!text) {
                return fail(text.message());
            }
            if (!out_path.empty()) {
                auto wrote = chaos::write_text_file(chaos::path_from_utf8(out_path), text.value());
                if (!wrote) {
                    return fail(wrote.message());
                }
                fmt::print(stderr, "wrote {}\n", out_path);
            } else {
                fmt::print("{}\n", text.value());
            }
            if (copy) {
                auto copied = chaos::copy_text(text.value());
                if (!copied) {
                    return fail(copied.message());
                }
                fmt::print(stderr, "copied to clipboard\n");
            }
            return 0;
        }
        if (templates->parsed()) {
            auto store = chaos::TemplateStore::load();
            if (templates_list->parsed()) {
                const auto def = store.default_id();
                fmt::print("dir: {}\n", chaos::path_to_utf8(store.templates_dir));
                fmt::print("default: {}\n\n", def);
                for (const auto& entry : store.entries) {
                    const char* mark = entry.id == def ? "*" : " ";
                    const auto src = entry.path ? chaos::path_to_utf8(*entry.path) : std::string("builtin");
                    fmt::print("{} {:<20}  {}  ({})\n", mark, entry.id, entry.name, src);
                    if (!entry.description.empty()) {
                        fmt::print("    {}\n", entry.description);
                    }
                }
                return 0;
            }
            if (templates_dir->parsed()) {
                fmt::print("home:      {}\n", chaos::path_to_utf8(chaos::chaos_home()));
                fmt::print("config:    {}\n", chaos::path_to_utf8(store.config_path));
                fmt::print("templates: {}\n", chaos::path_to_utf8(store.templates_dir));
                return 0;
            }
            if (templates_default->parsed()) {
                if (default_template.empty()) {
                    fmt::print("{}\n", store.default_id());
                } else {
                    auto saved = store.set_default(default_template);
                    if (!saved) {
                        return fail(saved.message());
                    }
                    fmt::print("default_template = {}\n", default_template);
                    fmt::print("wrote {}\n", chaos::path_to_utf8(store.config_path));
                }
                return 0;
            }
            if (templates_new->parsed()) {
                const std::string* name = new_name.empty() ? nullptr : &new_name;
                auto path = store.create_from_builtin(new_id, name);
                if (!path) {
                    return fail(path.message());
                }
                fmt::print("created {}\n", chaos::path_to_utf8(path.value()));
                fmt::print("editor: {}\n", chaos::preferred_editor());
                if (!no_edit) {
                    auto opened = chaos::open_in_editor(path.value());
                    if (!opened) {
                        return fail(opened.message());
                    }
                    fmt::print("saved — run `lagoon templates list` to see it\n");
                } else {
                    fmt::print("skipped editor (--no-edit); open the file yourself when ready\n");
                }
                return 0;
            }
            if (templates_edit->parsed()) {
                const auto id = edit_id.empty() ? store.default_id() : edit_id;
                auto path = store.editable_path(id);
                if (!path) {
                    return fail(path.message());
                }
                fmt::print("editing {}\n", chaos::path_to_utf8(path.value()));
                fmt::print("editor: {}\n", chaos::preferred_editor());
                auto opened = chaos::open_in_editor(path.value());
                if (!opened) {
                    return fail(opened.message());
                }
                return 0;
            }
        }
        if (projects->parsed()) {
            auto store = chaos::ProjectStore::load();
            if (!store.load_error.empty()) {
                return fail(store.load_error);
            }
            if (projects_list->parsed()) {
                fmt::print("file: {}\n", chaos::path_to_utf8(store.path));
                fmt::print("active: {}\n\n", store.active_id.value_or("(none)"));
                if (store.projects.empty()) {
                    fmt::print("(no saved projects)\n");
                    fmt::print("Add with: lagoon projects add <id> --source <path|url|github>\n");
                    return 0;
                }
                for (const auto& profile : store.projects) {
                    const char* mark = store.active_id && *store.active_id == profile.id ? "*" : " ";
                    fmt::print("{} {:<16}  [{:<12}]  {}\n", mark, profile.id, chaos::convention_label(profile.convention), profile.source);
                    if (profile.name != profile.id) {
                        fmt::print("    name: {}\n", profile.name);
                    }
                    fmt::print("    local_repo: {}\n", profile.local_repo.value_or("(unset)"));
                }
                return 0;
            }
            if (projects_dir->parsed()) {
                fmt::print("{}\n", chaos::path_to_utf8(store.path));
                return 0;
            }
            if (projects_add->parsed()) {
                auto convention = chaos::parse_convention(add_convention);
                if (!convention) {
                    return fail("unknown convention '" + add_convention + "' (use default or experimental)");
                }
                chaos::ProjectProfile profile;
                profile.id = add_id;
                profile.name = add_name.empty() ? add_id : add_name;
                profile.source = add_source;
                if (!add_branch.empty()) {
                    profile.branch = add_branch;
                }
                profile.convention = *convention;
                if (const auto* previous = store.get(add_id)) {
                    profile.local_repo = previous->local_repo;
                    profile.atlas_url = previous->atlas_url;
                }
                if (!add_local.empty()) {
                    profile.local_repo = add_local;
                }
                auto saved = store.upsert(profile);
                if (!saved) {
                    return fail(saved.message());
                }
                if (use_now) {
                    auto active = store.set_active(&profile.id);
                    if (!active) {
                        return fail(active.message());
                    }
                    fmt::print("active → {}\n", profile.id);
                }
                fmt::print("saved {} [{}] → {}\n", profile.id, chaos::convention_label(*convention), chaos::path_to_utf8(store.path));
                return 0;
            }
            if (projects_remove->parsed()) {
                auto removed = store.remove(remove_id);
                if (!removed) {
                    return fail(removed.message());
                }
                if (!removed.value()) {
                    return fail("unknown project '" + remove_id + "'");
                }
                fmt::print("removed {}\n", remove_id);
                return 0;
            }
            if (projects_use->parsed()) {
                auto active = store.set_active(&use_id);
                if (!active) {
                    return fail(active.message());
                }
                fmt::print("active_project = {}\n", use_id);
                return 0;
            }
            if (projects_convention->parsed()) {
                auto convention = chaos::parse_convention(convention_name);
                if (!convention) {
                    return fail("unknown convention '" + convention_name + "' (use default or experimental)");
                }
                const auto* existing = store.get(convention_id);
                if (existing == nullptr) {
                    return fail("unknown project '" + convention_id + "'");
                }
                auto profile = *existing;
                profile.convention = *convention;
                auto saved = store.upsert(profile);
                if (!saved) {
                    return fail(saved.message());
                }
                fmt::print("{} convention → {}\n", convention_id, chaos::convention_label(*convention));
                return 0;
            }
            if (projects_local->parsed()) {
                const auto* existing = store.get(local_id);
                if (existing == nullptr) {
                    return fail("unknown project '" + local_id + "'");
                }
                auto profile = *existing;
                const auto trimmed = chaos::trim_copy(local_path);
                if (trimmed.empty() || trimmed == "-") {
                    profile.local_repo.reset();
                    auto saved = store.upsert(profile);
                    if (!saved) {
                        return fail(saved.message());
                    }
                    fmt::print("{} local_repo cleared\n", local_id);
                    return 0;
                }
                const auto expanded = chaos::expand_user_path(trimmed);
                std::error_code error;
                if (!std::filesystem::is_directory(expanded, error)) {
                    return fail("not a directory: " + trimmed + " (expanded: " + chaos::path_to_utf8(expanded) + ")");
                }
                profile.local_repo = chaos::path_to_utf8(expanded);
                auto saved = store.upsert(profile);
                if (!saved) {
                    return fail(saved.message());
                }
                fmt::print("{} local_repo → {}\n", local_id, *profile.local_repo);
                return 0;
            }
        }
        if (claims->parsed()) {
            AtlasArgs args = atlas ? atlas.value() : AtlasArgs{};
            if (claims_list->parsed()) {
                std::string api;
                if (auto resolved = resolve_claims_api(client, args, list_api)) {
                    api = resolved.value();
                }
                std::optional<std::string> github;
                if (!input.empty() || !repo.empty()) {
                    if (auto loaded = load_db(client, args)) {
                        if (loaded.value().first.project && !loaded.value().first.project->github.empty()) {
                            github = loaded.value().first.project->github;
                        }
                    }
                }
                auto listed = chaos::load_claims(client, api.empty() ? nullptr : &api, github ? &*github : nullptr);
                if (!listed) {
                    return fail(listed.message());
                }
                fmt::print("source: {} · {} claim(s)\n", listed.value().second ? "live" : "unavailable", listed.value().first.size());
                if (!api.empty()) {
                    fmt::print("claimsApi: {}\n", api);
                }
                for (const auto& claim : listed.value().first) {
                    fmt::print("{:<12}  0x{:08x}-0x{:08x}  {}  {}\n", claim.module, claim.start, claim.end, claim.handle.value_or("-"), claim.id.value_or("-"));
                }
                return 0;
            }
            if (claims_instructions->parsed()) {
                auto api = resolve_claims_api(client, args, instructions_api);
                if (!api) {
                    return fail(api.message());
                }
                chaos::ClaimsClient coordinator(client, api.value());
                auto text = coordinator.instructions();
                if (!text) {
                    return fail(text.message());
                }
                fmt::print("{}\n", text.value());
                return 0;
            }
            if (claims_lock->parsed() || claims_renew->parsed() || claims_release->parsed()) {
                const std::string flag = claims_lock->parsed() ? lock_api : claims_renew->parsed() ? renew_api : release_api;
                auto api = resolve_claims_api(client, args, flag);
                if (!api) {
                    return fail(api.message());
                }
                auto session = require_session();
                if (!session) {
                    return fail(session.message());
                }
                chaos::ClaimsClient coordinator(client, api.value());
                if (claims_lock->parsed()) {
                    auto start = chaos::parse_u64_flexible(lock_start);
                    auto end = chaos::parse_u64_flexible(lock_end);
                    if (!start || !end) {
                        return fail("bad address");
                    }
                    if (*end <= *start) {
                        return fail("end must be > start (half-open range)");
                    }
                    const std::string* note = lock_note.empty() ? nullptr : &lock_note;
                    auto response = coordinator.try_lock(session.value(), lock_module, *start, *end, note);
                    if (!response) {
                        return fail(response.message());
                    }
                    if (response.value().claim && response.value().claim->id) {
                        fmt::print(stderr, "locked id={} as {}\n", *response.value().claim->id, session.value().handle);
                    }
                    fmt::print("{}\n", response.value().raw.empty() ? "ok" : response.value().raw);
                    return 0;
                }
                const auto id = claims_renew->parsed() ? renew_id : release_id;
                auto response = claims_renew->parsed() ? coordinator.renew(session.value(), id) : coordinator.release(session.value(), id);
                if (!response) {
                    return fail(response.message());
                }
                fmt::print("{}\n", response.value().raw.empty() ? "ok" : response.value().raw);
                fmt::print(stderr, "{} {}\n", claims_renew->parsed() ? "renewed" : "released", id);
                return 0;
            }
            if (claims_exchange->parsed()) {
                chaos::ClaimsClient coordinator(client, exchange_api);
                auto session = coordinator.exchange_github_token(github_token);
                if (!session) {
                    return fail(session.message());
                }
                fmt::print("export LAGOON_CLAIMS_SESSION='{}'\n", session.value().token);
                fmt::print("export LAGOON_CLAIMS_HANDLE='{}'\n", session.value().handle);
                fmt::print(stderr, "session ready for handle={} (paste exports into your shell)\n", session.value().handle);
                return 0;
            }
        }
    } catch (const std::exception& error) {
        return fail(error.what());
    }
    return 2;
}
