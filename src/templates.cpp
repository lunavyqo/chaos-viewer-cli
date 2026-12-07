#include "chaos/templates.hpp"

#include "chaos/cpp_migrate.hpp"
#include "chaos/util.hpp"

#include <toml++/toml.hpp>

#include <fmt/core.h>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <sstream>

namespace chaos {
namespace {

bool contains_level(const std::string_view* begin, const std::string_view* end, std::string_view value) {
    for (auto it = begin; it != end; ++it) {
        if (*it == value) {
            return true;
        }
    }
    return false;
}

std::string toml_basic(std::string_view text) {
    std::string out = "\"";
    for (char raw : text) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ch == '\\' || ch == '"') {
            out.push_back('\\');
            out.push_back(static_cast<char>(ch));
        } else if (ch == '\n') {
            out += "\\n";
        } else if (ch == '\r') {
            out += "\\r";
        } else if (ch == '\t') {
            out += "\\t";
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    out.push_back('"');
    return out;
}

std::string toml_array(const std::vector<std::string>& values) {
    std::string out = "[";
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            out += ", ";
        }
        out += toml_basic(values[index]);
    }
    out.push_back(']');
    return out;
}

void read_string_array(const toml::table& table, const char* key, std::vector<std::string>& out) {
    if (const auto* array = table[key].as_array()) {
        for (const auto& node : *array) {
            if (auto value = node.value<std::string>()) {
                out.push_back(*value);
            }
        }
    }
}

std::optional<std::string> read_string(const toml::table& table, const char* key) {
    if (auto value = table[key].value<std::string>()) {
        if (!value->empty()) {
            return *value;
        }
    }
    return std::nullopt;
}

void normalize_provenance_config(UserConfig& config) {
    if (!config.provenance_model || !provenance_model_index(*config.provenance_model)) {
        config.provenance_model = provenance_models[0].slug;
    }
    if (!contains_level(std::begin(provenance_reasoning_levels), std::end(provenance_reasoning_levels), config.provenance_reasoning)) {
        config.provenance_reasoning = "high";
    }
    if (!contains_level(std::begin(provenance_harness_presets), std::end(provenance_harness_presets), config.provenance_harness)) {
        config.provenance_harness = "grok-build";
    }
}

int cycle_index(int current, int delta, int count) {
    if (count <= 0) {
        return 0;
    }
    const int next = ((current + delta) % count + count) % count;
    return next;
}

std::string replace_all(std::string text, std::string_view key, std::string_view value) {
    std::size_t pos = 0;
    while ((pos = text.find(key, pos)) != std::string::npos) {
        text.replace(pos, key.size(), value);
        pos += value.size();
    }
    return text;
}

std::string expand_global(std::string text, const ProjectConfig& project, std::size_t count, const PromptOptions& options) {
    const std::string project_name = project.name.empty() ? "decomp" : project.name;
    const std::string github_target = project.github.empty() ? std::string() : " to " + project.github;
    std::string setup;
    if (project.setup) {
        setup = replace_all(*project.setup, "{github}", project.github);
    }
    const auto claims = join_strings(claims_and_cleanup_block(project, count, options.claims_session ? &*options.claims_session : nullptr), "\n");
    std::vector<std::pair<std::string, std::string>> map = {
        {"{project_name}", project_name},
        {"{github_target}", github_target},
        {"{section_claims}", claims},
        {"{near_miss_note}", project.near_miss_note.value_or("")},
        {"{read_first}", project.read_first.value_or("")},
        {"{claims_api}", project.claims_api.value_or("")},
        {"{compiler}", project.compiler.value_or("")},
        {"{cpp_note}", project.cpp_note.value_or("")},
        {"{github}", project.github},
        {"{setup}", setup},
        {"{rules}", project.rules.value_or("")},
        {"{n}", std::to_string(count)},
    };
    std::sort(map.begin(), map.end(), [](const auto& lhs, const auto& rhs) { return lhs.first.size() > rhs.first.size(); });
    for (const auto& item : map) {
        text = replace_all(std::move(text), item.first, item.second);
    }
    return text;
}

std::string fill_fn_placeholders(std::string text, const ProjectConfig& project, const ChaosFunction& function) {
    text = replace_all(std::move(text), "{github}", project.github);
    text = replace_all(std::move(text), "{name}", function.name);
    text = replace_all(std::move(text), "{module}", function.module);
    text = replace_all(std::move(text), "{addrHex}", format_hex(function.addr));
    text = replace_all(std::move(text), "{sizeHex}", format_hex(function.size));
    text = replace_all(std::move(text), "{addr}", format_u64(function.addr));
    text = replace_all(std::move(text), "{size}", format_u64(function.size));
    return text;
}

std::string expand_function(std::string text, const ProjectConfig& project, const ChaosFunction& function, const FunctionDetail* detail,
                            const PromptOptions& options) {
    const std::string verify = project.verify_command ? fill_fn_placeholders(*project.verify_command, project, function) : std::string();
    const std::string section_verify = verify.empty() ? std::string() : "VERIFY:\n  " + verify;
    std::string section_sibling;
    if (function.sibling) {
        section_sibling = "CLOSEST MATCHED SIBLING (opcode similarity " + (function.sim ? format_f64(*function.sim) : std::string("undefined")) +
                          "): src/" + *function.sibling + ".c[pp] - use it as your scaffold.";
    }
    const std::string section_floor =
        function.floor ? "WARNING: previously parked as \"" + *function.floor + "\" - check the sec 6e-6g levers before grinding." : std::string();
    std::string draft;
    std::string draft_div;
    std::string section_draft;
    if (const auto near = resolve_near_miss_draft(function, detail, options)) {
        draft = trim_end_copy(near->text);
        draft_div = near->draft_div ? format_u64(*near->draft_div) : "undefined";
        section_draft = "A NEAR-MISS DRAFT EXISTS (" + draft_div +
                        " instruction(s) from matching) - START FROM THIS, do not re-decompile:\n```c\n" + draft + "\n```";
    }
    if (const auto ghidra = resolve_ghidra_draft(function, detail, options)) {
        const std::string body = trim_end_copy(*ghidra);
        const std::string block =
            "GHIDRA DECOMPILER DRAFT (approximate C — NOT byte-matching). Use for structure / types / callees, then REWRITE so mwccarm + verify MATCH:\n```c\n" +
            body + "\n```";
        if (section_draft.empty()) {
            section_draft = block;
        } else {
            section_draft += "\n\n" + block;
        }
        if (draft.empty()) {
            draft = body;
        }
    }
    std::string disasm;
    std::string section_disasm;
    if (detail && detail->disasm && !detail->disasm->empty()) {
        constexpr std::size_t max_lines = 90;
        const auto& lines = *detail->disasm;
        const bool truncated = lines.size() > max_lines;
        std::vector<std::string> body;
        if (truncated) {
            body.insert(body.end(), lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(max_lines));
            body.push_back("... (" + std::to_string(lines.size() - max_lines) + " more lines omitted)");
        } else {
            body = lines;
        }
        if (detail->pool && !detail->pool->empty()) {
            body.emplace_back();
            body.emplace_back("pool slots:");
            std::size_t shown = 0;
            for (const auto& slot : *detail->pool) {
                if (shown >= 40) {
                    break;
                }
                body.push_back("  " + slot);
                ++shown;
            }
        }
        disasm = join_strings(body, "\n");
        const std::string header = truncated ? "TARGET DISASSEMBLY (first " + std::to_string(max_lines) + " of " + std::to_string(lines.size()) +
                                                   " lines, annotated):"
                                             : "TARGET DISASSEMBLY (annotated, callees resolved):";
        section_disasm = header + "\n```\n" + disasm + "\n```";
    }
    const std::string pool = detail && detail->pool ? join_strings(*detail->pool, "\n") : std::string();
    std::vector<std::pair<std::string, std::string>> map = {
        {"{name}", function.name},
        {"{module}", function.module},
        {"{id}", function.id},
        {"{addrHex}", format_hex(function.addr)},
        {"{sizeHex}", format_hex(function.size)},
        {"{addr}", format_u64(function.addr)},
        {"{size}", format_u64(function.size)},
        {"{github}", project.github},
        {"{project_name}", project.name.empty() ? "decomp" : project.name},
        {"{verify}", verify},
        {"{section_verify}", section_verify},
        {"{sibling}", function.sibling.value_or("")},
        {"{sim}", function.sim ? format_f64(*function.sim) : "undefined"},
        {"{section_sibling}", section_sibling},
        {"{floor}", function.floor.value_or("")},
        {"{section_floor}", section_floor},
        {"{div}", function.div ? format_u64(*function.div) : ""},
        {"{cat}", function.cat.value_or("")},
        {"{author}", function.author.value_or("")},
        {"{draft_div}", draft_div},
        {"{section_draft}", section_draft},
        {"{section_disasm}", section_disasm},
        {"{disasm}", disasm},
        {"{draft}", draft},
        {"{pool}", pool},
    };
    std::sort(map.begin(), map.end(), [](const auto& lhs, const auto& rhs) { return lhs.first.size() > rhs.first.size(); });
    for (const auto& item : map) {
        text = replace_all(std::move(text), item.first, item.second);
    }
    return text;
}

void seed_example_template(const std::filesystem::path& dir) {
    const auto path = dir / "short.toml";
    std::error_code error;
    if (std::filesystem::exists(path, error)) {
        return;
    }
    bool has_toml = false;
    if (std::filesystem::exists(dir, error)) {
        for (const auto& entry : std::filesystem::directory_iterator(dir, error)) {
            if (entry.path().extension() == ".toml") {
                has_toml = true;
                break;
            }
        }
    }
    if (has_toml || error) {
        return;
    }
    const char* example = R"TOML(# Example user prompt template for Lagoon.
# Copy and edit; filename stem = template id (here: "short").
# Placeholders: see docs/prompt-templates.md

name = "Short"
description = "Compact match task (header + function + footer)"

header = """
Match {n} {project_name} function(s) byte-for-byte.
Compiler: {compiler}
Setup: {setup}
"""

function = """
======================================================================
FUNCTION: {name}   module: {module}   addr: 0x{addrHex}   size: {size}
{section_verify}
{section_sibling}
{section_draft}
{section_disasm}
"""

footer = """
{section_claims}
Rules: {rules}
When it matches, open a **draft** PR{github_target} (`gh pr create --draft`).
`match:` track = verified matches only. `wip:` track = near-miss + try logs.
Reuse only an existing **draft** on that track; never add to a ready PR.
"""
)TOML";
    (void)write_text_file(path, example);
}

Result<TemplateEntry> load_user_template(const std::filesystem::path& path) {
    auto text = read_text_file(path);
    if (!text) {
        return Result<TemplateEntry>::failure(text.message());
    }
    toml::table table;
    try {
        table = toml::parse(text.value());
    } catch (const std::exception& error) {
        return Result<TemplateEntry>::failure(std::string("parse ") + path_to_utf8(path) + ": " + error.what());
    }
    UserTemplateFile file;
    file.name = table["name"].value_or(std::string());
    file.description = table["description"].value_or(std::string());
    file.header = table["header"].value_or(std::string());
    file.function = table["function"].value_or(std::string());
    file.footer = table["footer"].value_or(std::string());
    const std::string id = path_to_utf8(path.stem());
    if (file.name.empty()) {
        file.name = id;
    }
    if (trim_copy(file.function).empty()) {
        return Result<TemplateEntry>::failure("template '" + id + "' is missing a non-empty `function` string");
    }
    TemplateEntry entry;
    entry.id = id.empty() ? "template" : id;
    entry.name = file.name;
    entry.description = file.description;
    entry.builtin = false;
    entry.user = std::move(file);
    entry.path = path;
    return entry;
}

void write_optional(std::ostringstream& out, const char* key, const std::optional<std::string>& value) {
    if (value) {
        out << key << " = " << toml_basic(*value) << '\n';
    }
}

}  // namespace

std::string_view canonical_template_id(std::string_view id) { return id; }

bool is_builtin_template_id(std::string_view id) {
    const auto key = canonical_template_id(id);
    return key == builtin_template_id || key == builtin_experimental_id || key == cpp_migrate_id;
}

std::optional<std::size_t> provenance_model_index(std::string_view slug) {
    for (std::size_t index = 0; index < provenance_model_count; ++index) {
        if (slug == provenance_models[index].slug) {
            return index;
        }
    }
    return std::nullopt;
}

std::string provenance_model_label_for(std::string_view slug) {
    if (const auto index = provenance_model_index(slug)) {
        return provenance_models[*index].label;
    }
    return std::string(slug);
}

UserConfig load_user_config(const std::filesystem::path& path) {
    UserConfig config;
    auto text = read_text_file(path);
    if (!text) {
        return config;
    }
    try {
        const auto table = toml::parse(text.value());
        if (auto value = table["default_template"].value<std::string>(); value && !value->empty()) {
            config.default_template = *value;
        }
        config.active_project = read_string(table, "active_project");
        config.default_agent = read_string(table, "default_agent");
        config.grok_bin = read_string(table, "grok_bin");
        config.codex_bin = read_string(table, "codex_bin");
        config.claude_bin = read_string(table, "claude_bin");
        config.antigravity_bin = read_string(table, "antigravity_bin");
        config.cursor_bin = read_string(table, "cursor_bin");
        config.grok_mode = read_string(table, "grok_mode");
        read_string_array(table, "grok_extra_args", config.grok_extra_args);
        read_string_array(table, "codex_extra_args", config.codex_extra_args);
        read_string_array(table, "claude_extra_args", config.claude_extra_args);
        read_string_array(table, "antigravity_extra_args", config.antigravity_extra_args);
        read_string_array(table, "cursor_extra_args", config.cursor_extra_args);
        config.opencode_bin = read_string(table, "opencode_bin");
        read_string_array(table, "opencode_extra_args", config.opencode_extra_args);
        config.grok_default_repo = read_string(table, "grok_default_repo");
        if (auto value = table["agent_isolate_worktrees"].value<bool>()) {
            config.agent_isolate_worktrees = *value;
        }
        config.grok_terminal = read_string(table, "grok_terminal");
        config.provenance_model = read_string(table, "provenance_model");
        if (auto value = table["provenance_reasoning"].value<std::string>(); value && !value->empty()) {
            config.provenance_reasoning = *value;
        }
        if (auto value = table["provenance_harness"].value<std::string>(); value && !value->empty()) {
            config.provenance_harness = *value;
        }
    } catch (const std::exception&) {
        return UserConfig{};
    }
    return config;
}

Result<void> save_user_config(const std::filesystem::path& path, const UserConfig& config) {
    std::ostringstream out;
    out << "default_template = " << toml_basic(config.default_template) << '\n';
    write_optional(out, "active_project", config.active_project);
    write_optional(out, "default_agent", config.default_agent);
    write_optional(out, "grok_bin", config.grok_bin);
    write_optional(out, "codex_bin", config.codex_bin);
    write_optional(out, "claude_bin", config.claude_bin);
    write_optional(out, "antigravity_bin", config.antigravity_bin);
    write_optional(out, "cursor_bin", config.cursor_bin);
    write_optional(out, "grok_mode", config.grok_mode);
    out << "grok_extra_args = " << toml_array(config.grok_extra_args) << '\n';
    out << "codex_extra_args = " << toml_array(config.codex_extra_args) << '\n';
    out << "claude_extra_args = " << toml_array(config.claude_extra_args) << '\n';
    out << "antigravity_extra_args = " << toml_array(config.antigravity_extra_args) << '\n';
    out << "cursor_extra_args = " << toml_array(config.cursor_extra_args) << '\n';
    write_optional(out, "opencode_bin", config.opencode_bin);
    out << "opencode_extra_args = " << toml_array(config.opencode_extra_args) << '\n';
    write_optional(out, "grok_default_repo", config.grok_default_repo);
    out << "agent_isolate_worktrees = " << (config.agent_isolate_worktrees ? "true" : "false") << '\n';
    write_optional(out, "grok_terminal", config.grok_terminal);
    write_optional(out, "provenance_model", config.provenance_model);
    out << "provenance_reasoning = " << toml_basic(config.provenance_reasoning) << '\n';
    out << "provenance_harness = " << toml_basic(config.provenance_harness) << '\n';
    return write_text_file(path, out.str());
}

std::string preferred_editor() {
    if (const auto visual = env_var("VISUAL"); visual && !trim_copy(*visual).empty()) {
        return trim_copy(*visual);
    }
    if (const auto editor = env_var("EDITOR"); editor && !trim_copy(*editor).empty()) {
        return trim_copy(*editor);
    }
    return "nano";
}

Result<void> open_in_editor(const std::filesystem::path& path) {
    const std::string editor = preferred_editor();
    std::string quoted = path_to_utf8(path);
    std::string escaped;
    for (char ch : quoted) {
        if (ch == '"') {
            escaped += "\\\"";
        } else {
            escaped.push_back(ch);
        }
    }
    const std::string command = editor + " \"" + escaped + "\"";
#ifdef _WIN32
    const auto shell = which_cmd("sh");
    std::filesystem::path program;
    std::vector<std::string> args;
    if (shell) {
        program = *shell;
        args = {"-c", command};
    } else {
        program = path_from_utf8("cmd");
        args = {"/c"};
        std::error_code error;
        if (std::filesystem::exists(path_from_utf8(editor), error)) {
            args.push_back(editor);
        } else {
            std::istringstream words(editor);
            std::string word;
            while (words >> word) {
                args.push_back(word);
            }
        }
        args.push_back(path_to_utf8(path));
    }
#else
    const auto program = path_from_utf8("sh");
    const std::vector<std::string> args = {"-c", command};
#endif
    const auto ran = run_command(program, args, nullptr, false);
    if (!ran.ok()) {
        std::string message = "editor '" + editor + "' exited with " + std::to_string(ran.status);
        const auto detail = trim_copy(ran.err.empty() ? ran.out : ran.err);
        if (!detail.empty()) {
            message += ": " + detail;
        }
        return Result<void>::failure(std::move(message));
    }
    return Result<void>::success();
}

Result<std::string> sanitize_template_id(std::string_view raw) {
    const std::string text = trim_copy(raw);
    if (text.empty()) {
        return Result<std::string>::failure("template id is empty");
    }
    if (text.size() > 64) {
        return Result<std::string>::failure("template id too long (max 64)");
    }
    if (!std::isalnum(static_cast<unsigned char>(text.front()))) {
        return Result<std::string>::failure("template id must start with a letter or digit");
    }
    for (std::size_t index = 1; index < text.size(); ++index) {
        const auto ch = static_cast<unsigned char>(text[index]);
        if (!std::isalnum(ch) && text[index] != '-' && text[index] != '_') {
            return Result<std::string>::failure("template id may only contain letters, digits, '-' and '_'");
        }
    }
    return text;
}

std::string chaos_viewer_scaffold_toml(std::string_view display_name) {
    std::string name(display_name);
    for (char& ch : name) {
        if (ch == '"') {
            ch = '\'';
        }
    }
    return "# Prompt template for Lagoon\n"
           "# File stem = template id. Edit, save, quit the editor — lagoon reloads the list.\n"
           "# Placeholders: docs/prompt-templates.md\n"
           "# This file starts as an editable copy of the built-in Lagoon layout.\n"
           "\n"
           "name = \"" +
           name +
           "\"\n"
           "description = \"Editable copy of the Lagoon prompt\"\n"
           "\n"
           "header = \"\"\"\n"
           "Match {n} {project_name} function(s) to the retail binary, byte-for-byte.\n"
           "\n"
           "SETUP (once): {setup}\n"
           "\n"
           "COMPILER: {compiler}\n"
           "{cpp_note}\n"
           "\n"
           "READ FIRST: {read_first}\n"
           "\"\"\"\n"
           "\n"
           "function = \"\"\"\n"
           "======================================================================\n"
           "FUNCTION: {name}   module: {module}   addr: 0x{addrHex}   size: {size} bytes\n"
           "{section_verify}\n"
           "{section_sibling}\n"
           "{section_floor}\n"
           "{section_draft}\n"
           "{section_disasm}\n"
           "\"\"\"\n"
           "\n"
           "footer = \"\"\"\n"
           "Rules: {rules}\n"
           "{section_claims}\n"
           "\n"
           "Matched means byte-identical - iterate until the verify command reports a MATCH.\n"
           "When it matches, fork the repo and open a **draft** pull request{github_target} against its default branch\n"
           "(`gh pr create --draft`). Two tracks: `match:` PRs for byte-identical src/ only;\n"
           "`wip:` PRs for near-miss C and try/attempt logs. Reuse only an existing **draft**\n"
           "on that track; never add to a ready/non-draft PR; never mix tracks.\n"
           "\n"
           "{near_miss_note}\n"
           "\"\"\"\n";
}

std::string render_user_template(const UserTemplateFile& file, const ProjectConfig& project, const std::vector<FunctionPrompt>& functions,
                                 const PromptOptions& options) {
    const ProjectConfig resolved = ProjectConfig::resolve_for_prompt(project, options.local_repo ? &*options.local_repo : nullptr);
    const std::size_t count = functions.empty() ? 1 : functions.size();
    std::vector<std::string> parts;
    if (!trim_copy(file.header).empty()) {
        parts.push_back(expand_global(file.header, resolved, count, options));
    }
    for (const auto& item : functions) {
        parts.push_back(expand_function(file.function, resolved, item.function, item.detail ? &*item.detail : nullptr, options));
    }
    if (!trim_copy(file.footer).empty()) {
        parts.push_back(expand_global(file.footer, resolved, count, options));
    }
    return append_quick_addition(join_strings(parts, "\n\n"), options);
}

TemplateStore TemplateStore::load() {
    const auto home = chaos_home();
    TemplateStore store;
    store.config_path = home / "config.toml";
    store.templates_dir = home / "templates";
    std::error_code error;
    std::filesystem::create_directories(store.templates_dir, error);
    store.config = load_user_config(store.config_path);
    normalize_provenance_config(store.config);
    seed_example_template(store.templates_dir);
    store.entries.push_back(TemplateEntry{builtin_template_id, builtin_template_name,
                                          "Stock: match task + MATCH_RESULT attempt tree + matchProvenance (default)", true, std::nullopt,
                                          std::nullopt});
    store.entries.push_back(TemplateEntry{builtin_experimental_id, builtin_experimental_name,
                                          "Same body as lagoon (kept for older default_template ids)", true, std::nullopt, std::nullopt});
    store.entries.push_back(TemplateEntry{cpp_migrate_id, cpp_migrate_name,
                                          "C++ remake: review runbook, idiomatic readable C++, byte-match (Phase 1 layout-free by default)", true,
                                          std::nullopt, std::nullopt});
    std::vector<std::filesystem::path> files;
    if (std::filesystem::exists(store.templates_dir, error)) {
        for (const auto& entry : std::filesystem::directory_iterator(store.templates_dir, error)) {
            if (entry.path().extension() == ".toml") {
                files.push_back(entry.path());
            }
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& path : files) {
        auto loaded = load_user_template(path);
        if (loaded) {
            store.entries.push_back(std::move(loaded.value()));
        } else {
            fmt::print(stderr, "lagoon: skip template {}: {}\n", path_to_utf8(path), loaded.message());
        }
    }
    return store;
}

std::string TemplateStore::default_id() const {
    if (get(config.default_template) != nullptr) {
        return std::string(canonical_template_id(config.default_template));
    }
    return builtin_template_id;
}

const TemplateEntry* TemplateStore::get(std::string_view id) const {
    const auto key = canonical_template_id(id);
    for (const auto& entry : entries) {
        if (entry.id == key) {
            return &entry;
        }
    }
    return nullptr;
}

std::optional<std::size_t> TemplateStore::index_of(std::string_view id) const {
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (entries[index].id == id) {
            return index;
        }
    }
    return std::nullopt;
}

std::string TemplateStore::cycle_id(std::string_view current, int delta) const {
    if (entries.empty()) {
        return builtin_template_id;
    }
    const int index = static_cast<int>(index_of(current).value_or(0));
    const int next = cycle_index(index, delta, static_cast<int>(entries.size()));
    return entries[static_cast<std::size_t>(next)].id;
}

Result<void> TemplateStore::set_default(std::string_view id) {
    if (get(id) == nullptr) {
        return Result<void>::failure("unknown template id '" + std::string(id) + "'");
    }
    config.default_template = std::string(canonical_template_id(id));
    return save_user_config(config_path, config);
}

Result<void> TemplateStore::set_default_agent(std::string_view agent_id) {
    config.default_agent = std::string(agent_id);
    return save_user_config(config_path, config);
}

std::string TemplateStore::provenance_model() const {
    if (config.provenance_model && provenance_model_index(*config.provenance_model)) {
        return *config.provenance_model;
    }
    return provenance_models[0].slug;
}

std::string TemplateStore::provenance_model_label() const { return provenance_model_label_for(provenance_model()); }

std::string TemplateStore::provenance_reasoning() const {
    if (contains_level(std::begin(provenance_reasoning_levels), std::end(provenance_reasoning_levels), config.provenance_reasoning)) {
        return config.provenance_reasoning;
    }
    return "high";
}

std::string TemplateStore::provenance_harness() const {
    if (contains_level(std::begin(provenance_harness_presets), std::end(provenance_harness_presets), config.provenance_harness)) {
        return config.provenance_harness;
    }
    return "grok-build";
}

Result<std::string> TemplateStore::set_provenance_model(std::string_view slug) {
    if (!provenance_model_index(slug)) {
        return Result<std::string>::failure("unknown model slug '" + std::string(slug) + "'");
    }
    config.provenance_model = std::string(slug);
    auto saved = save_user_config(config_path, config);
    if (!saved) {
        return Result<std::string>::failure(saved.message());
    }
    return provenance_model();
}

Result<std::string> TemplateStore::cycle_provenance_reasoning(int delta) {
    int current = 0;
    const int count = static_cast<int>(std::size(provenance_reasoning_levels));
    for (int index = 0; index < count; ++index) {
        if (provenance_reasoning_levels[static_cast<std::size_t>(index)] == config.provenance_reasoning) {
            current = index;
            break;
        }
    }
    config.provenance_reasoning = std::string(provenance_reasoning_levels[static_cast<std::size_t>(cycle_index(current, delta, count))]);
    auto saved = save_user_config(config_path, config);
    if (!saved) {
        return Result<std::string>::failure(saved.message());
    }
    return provenance_reasoning();
}

Result<std::string> TemplateStore::cycle_provenance_harness(int delta) {
    int current = 0;
    const int count = static_cast<int>(std::size(provenance_harness_presets));
    for (int index = 0; index < count; ++index) {
        if (provenance_harness_presets[static_cast<std::size_t>(index)] == config.provenance_harness) {
            current = index;
            break;
        }
    }
    config.provenance_harness = std::string(provenance_harness_presets[static_cast<std::size_t>(cycle_index(current, delta, count))]);
    auto saved = save_user_config(config_path, config);
    if (!saved) {
        return Result<std::string>::failure(saved.message());
    }
    return provenance_harness();
}

void TemplateStore::reload() {
    auto fresh = load();
    config = std::move(fresh.config);
    entries = std::move(fresh.entries);
}

const std::filesystem::path* TemplateStore::path_for(std::string_view id) const {
    const auto* entry = get(id);
    if (entry == nullptr || !entry->path) {
        return nullptr;
    }
    return &*entry->path;
}

Result<std::filesystem::path> TemplateStore::editable_path(std::string_view id) const {
    if (is_builtin_template_id(id)) {
        return Result<std::filesystem::path>::failure("'" + std::string(id) +
                                                      "' is built-in and has no file; press n (or `lagoon templates new`) to make an editable copy");
    }
    const auto* path = path_for(id);
    if (path == nullptr) {
        return Result<std::filesystem::path>::failure("unknown template id '" + std::string(id) + "'");
    }
    std::error_code error;
    if (!std::filesystem::exists(*path, error)) {
        return Result<std::filesystem::path>::failure("template file missing: " + path_to_utf8(*path));
    }
    return *path;
}

Result<std::filesystem::path> TemplateStore::create_from_builtin(std::string_view id, const std::string* display_name) const {
    auto clean = sanitize_template_id(id);
    if (!clean) {
        return Result<std::filesystem::path>::failure(clean.message());
    }
    if (is_builtin_template_id(clean.value())) {
        return Result<std::filesystem::path>::failure("'" + clean.value() + "' is reserved for a built-in template");
    }
    std::error_code error;
    std::filesystem::create_directories(templates_dir, error);
    const auto path = templates_dir / (clean.value() + ".toml");
    if (std::filesystem::exists(path, error)) {
        return Result<std::filesystem::path>::failure("template already exists: " + path_to_utf8(path));
    }
    std::string name = clean.value();
    if (display_name != nullptr && !trim_copy(*display_name).empty()) {
        name = trim_copy(*display_name);
    }
    auto wrote = write_text_file(path, chaos_viewer_scaffold_toml(name));
    if (!wrote) {
        return Result<std::filesystem::path>::failure(wrote.message());
    }
    return path;
}

Result<std::string> TemplateStore::render(std::string_view id, const ProjectConfig& project, const std::vector<FunctionPrompt>& functions,
                                          const PromptOptions& options) const {
    const auto* entry = get(id);
    if (entry == nullptr) {
        return Result<std::string>::failure("unknown template '" + std::string(id) + "'");
    }
    if (entry->builtin && entry->id == cpp_migrate_id) {
        return build_cpp_migrate_prompt(project, functions, options);
    }
    if (entry->builtin) {
        return build_builtin_prompt(project, functions, options);
    }
    if (!entry->user) {
        return Result<std::string>::failure("template '" + std::string(id) + "' has no body");
    }
    return render_user_template(*entry->user, project, functions, options);
}

}  // namespace chaos
