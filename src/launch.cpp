#include "chaos/launch.hpp"

#include "chaos/templates.hpp"
#include "chaos/util.hpp"

#include <chrono>
#include <cctype>
#include <sstream>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace chaos {
namespace {

std::string shell_path(const std::filesystem::path& path) {
    std::string text = path_to_utf8(path);
    for (char& ch : text) {
        if (ch == '\\') {
            ch = '/';
        }
    }
    return text;
}

std::string shell_single_quote(std::string_view text) {
    std::string out = "'";
    for (char ch : text) {
        if (ch == '\'') {
            out += "'\\''";
        } else {
            out.push_back(ch);
        }
    }
    out.push_back('\'');
    return out;
}

bool arg_present(const std::vector<std::string>& args, std::string_view flag) {
    for (const auto& arg : args) {
        if (arg == flag) {
            return true;
        }
    }
    return false;
}

std::filesystem::path git_program() {
    if (const auto found = which_cmd("git")) {
        return *found;
    }
    return path_from_utf8("git");
}

bool is_git_work_tree(const std::filesystem::path& path) {
    const auto ran = run_command(git_program(), {"-C", path_to_utf8(path), "rev-parse", "--is-inside-work-tree"}, nullptr, false);
    return ran.ok() && trim_copy(ran.out) == "true";
}

std::optional<std::filesystem::path> git_path(const std::filesystem::path& primary, std::string_view spec) {
    const auto ran = run_command(git_program(), {"-C", path_to_utf8(primary), "rev-parse", "--git-path", std::string(spec)}, nullptr, false);
    if (!ran.ok()) {
        return std::nullopt;
    }
    const std::string raw = trim_copy(ran.out);
    if (raw.empty()) {
        return std::nullopt;
    }
    const auto path = path_from_utf8(raw);
    if (path.is_absolute()) {
        return path;
    }
    return primary / path;
}

Result<void> ensure_chaos_worktrees_excluded(const std::filesystem::path& primary) {
    const auto exclude = git_path(primary, "info/exclude");
    if (!exclude) {
        return Result<void>::success();
    }
    std::error_code error;
    if (exclude->has_parent_path()) {
        std::filesystem::create_directories(exclude->parent_path(), error);
    }
    std::string existing;
    if (auto text = read_text_file(*exclude)) {
        existing = text.value();
    }
    std::size_t start = 0;
    while (start <= existing.size()) {
        const auto end = existing.find('\n', start);
        auto line = trim_copy(existing.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (line == ".chaos-worktrees/" || line == ".chaos-worktrees" || line == "/.chaos-worktrees/") {
            return Result<void>::success();
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    if (!existing.empty() && existing.back() != '\n') {
        existing.push_back('\n');
    }
    existing += "# Chaos isolated agent worktrees (local only)\n.chaos-worktrees/\n";
    return write_text_file(*exclude, existing);
}

void symlink_shared_dir(const std::filesystem::path& primary, const std::filesystem::path& worktree, const char* name) {
    const auto src = primary / name;
    const auto dst = worktree / name;
    std::error_code error;
    if (!std::filesystem::exists(src, error) || std::filesystem::exists(dst, error)) {
        return;
    }
    std::filesystem::create_directory_symlink(src, dst, error);
#ifdef _WIN32
    if (error) {
        if (const auto cmd = which_cmd("cmd")) {
            (void)run_command(*cmd, {"/c", "mklink", "/J", path_to_utf8(dst), path_to_utf8(src)}, nullptr, true);
        }
    }
#else
    (void)error;
#endif
}

std::uint64_t process_id() {
#ifdef _WIN32
    return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    return static_cast<std::uint64_t>(getpid());
#endif
}

Result<void> spawn_detached(const std::filesystem::path& program, const std::vector<std::string>& args) {
#ifdef _WIN32
    auto quote = [](const std::wstring& text) {
        std::wstring out = L"\"";
        for (wchar_t ch : text) {
            if (ch == L'"') {
                out += L"\\\"";
            } else {
                out.push_back(ch);
            }
        }
        out.push_back(L'"');
        return out;
    };
    std::wstring command = quote(program.wstring());
    for (const auto& arg : args) {
        command += L" ";
        command += quote(path_from_utf8(arg).wstring());
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &startup, &process)) {
        return Result<void>::failure("failed to start process");
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return Result<void>::success();
#else
    const pid_t pid = fork();
    if (pid < 0) {
        return Result<void>::failure("fork failed");
    }
    if (pid == 0) {
        setsid();
        const pid_t inner = fork();
        if (inner == 0) {
            std::vector<std::string> storage;
            storage.push_back(program.string());
            storage.insert(storage.end(), args.begin(), args.end());
            std::vector<char*> argv;
            for (auto& item : storage) {
                argv.push_back(item.data());
            }
            argv.push_back(nullptr);
            execvp(argv[0], argv.data());
            _exit(127);
        }
        _exit(inner < 0 ? 127 : 0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return Result<void>::success();
#endif
}

void chmod_runnable(const std::filesystem::path& path) {
#ifndef _WIN32
    std::error_code error;
    std::filesystem::permissions(path,
                                 std::filesystem::perms::owner_read | std::filesystem::perms::owner_write | std::filesystem::perms::owner_exec |
                                     std::filesystem::perms::group_read | std::filesystem::perms::group_exec | std::filesystem::perms::others_read |
                                     std::filesystem::perms::others_exec,
                                 error);
#else
    (void)path;
#endif
}

TerminalHost detect_host() {
#ifdef _WIN32
    return TerminalHost::Windows;
#elif defined(__APPLE__)
    return TerminalHost::MacTerminal;
#else
    return TerminalHost::Linux;
#endif
}

const char* const* bin_candidates(AgentKind kind, std::size_t& count) {
    switch (kind) {
    case AgentKind::Grok: {
        static const char* names[] = {"grok", "agent"};
        count = 2;
        return names;
    }
    case AgentKind::Codex: {
        static const char* names[] = {"codex"};
        count = 1;
        return names;
    }
    case AgentKind::Claude: {
        static const char* names[] = {"claude"};
        count = 1;
        return names;
    }
    case AgentKind::Cursor: {
        static const char* names[] = {"cursor-agent"};
        count = 1;
        return names;
    }
    case AgentKind::OpenCode: {
        static const char* names[] = {"opencode"};
        count = 1;
        return names;
    }
    case AgentKind::Antigravity: {
        static const char* names[] = {"agy", "antigravity"};
        count = 2;
        return names;
    }
    }
    count = 0;
    return nullptr;
}

Result<std::string> spawn_linux_terminal(std::string_view shell_cmd) {
    std::vector<std::pair<std::string, std::vector<std::string>>> candidates;
    if (const auto terminal = env_var("TERMINAL"); terminal && !terminal->empty()) {
        candidates.push_back({*terminal, {"-e", "bash", "-lc", std::string(shell_cmd)}});
    }
    const char* names[] = {"ghostty", "kitty", "alacritty", "wezterm", "gnome-terminal", "konsole", "xfce4-terminal", "xterm"};
    for (const char* name : names) {
        std::vector<std::string> args;
        if (std::string_view(name) == "gnome-terminal" || std::string_view(name) == "xfce4-terminal") {
            args = {"--", "bash", "-lc", std::string(shell_cmd)};
        } else if (std::string_view(name) == "wezterm") {
            args = {"start", "--", "bash", "-lc", std::string(shell_cmd)};
        } else {
            args = {"-e", "bash", "-lc", std::string(shell_cmd)};
        }
        candidates.push_back({name, std::move(args)});
    }
    for (const auto& candidate : candidates) {
        std::filesystem::path program = path_from_utf8(candidate.first);
        if (!which_cmd(candidate.first) && !std::filesystem::is_regular_file(program)) {
            continue;
        }
        if (const auto found = which_cmd(candidate.first)) {
            program = *found;
        }
        if (spawn_detached(program, candidate.second)) {
            return candidate.first + " (new window)";
        }
    }
    return Result<std::string>::failure("no terminal emulator found — set $TERMINAL or grok_terminal in config.toml (or install gnome-terminal / kitty / …)");
}

Result<std::string> spawn_windows_cmd(std::string_view shell_cmd) {
    const std::string bash = "bash -lc " + shell_single_quote(shell_cmd);
    if (const auto wt = which_cmd("wt")) {
        auto spawned = spawn_detached(*wt, {"new-tab", "cmd", "/k", bash});
        if (!spawned) {
            return Result<std::string>::failure("wt");
        }
        return std::string("Windows Terminal (new tab)");
    }
    const auto cmd = which_cmd("cmd").value_or(path_from_utf8("cmd"));
    auto spawned = spawn_detached(cmd, {"/c", "start", "cmd", "/k", bash});
    if (!spawned) {
        return Result<std::string>::failure("cmd start");
    }
    return std::string("cmd (new window)");
}

Result<std::string> spawn_macos_terminal(std::string_view shell_cmd, const std::string* handoff_tag) {
    auto script = write_run_script_tagged(shell_cmd, handoff_tag);
    if (!script) {
        return Result<std::string>::failure(script.message());
    }
    const std::string shown = shell_path(script.value());
    if (const auto open = which_cmd("open")) {
        const auto ran = run_command(*open, {path_to_utf8(script.value())}, nullptr, true);
        if (ran.ok()) {
            return "Terminal (`open` " + shown + ")";
        }
    }
    return Result<std::string>::failure("could not open Terminal to run the agent. Script left at: " + shown);
}

}  // namespace

std::optional<AgentKind> parse_agent_kind(std::string_view text) {
    const std::string lower = ascii_lower(trim_copy(text));
    if (lower == "grok" || lower == "grok-build" || lower == "xai") {
        return AgentKind::Grok;
    }
    if (lower == "codex" || lower == "openai-codex" || lower == "oai") {
        return AgentKind::Codex;
    }
    if (lower == "claude" || lower == "claude-code" || lower == "anthropic") {
        return AgentKind::Claude;
    }
    if (lower == "cursor" || lower == "cursor-agent" || lower == "cursor-cli") {
        return AgentKind::Cursor;
    }
    if (lower == "opencode" || lower == "open-code" || lower == "sst") {
        return AgentKind::OpenCode;
    }
    if (lower == "antigravity" || lower == "agy" || lower == "anti-gravity") {
        return AgentKind::Antigravity;
    }
    return std::nullopt;
}

const char* agent_id(AgentKind kind) {
    switch (kind) {
    case AgentKind::Grok:
        return "grok";
    case AgentKind::Codex:
        return "codex";
    case AgentKind::Claude:
        return "claude";
    case AgentKind::Cursor:
        return "cursor";
    case AgentKind::OpenCode:
        return "opencode";
    case AgentKind::Antigravity:
        return "antigravity";
    }
    return "grok";
}

const char* agent_label(AgentKind kind) {
    switch (kind) {
    case AgentKind::Grok:
        return "Grok Build";
    case AgentKind::Codex:
        return "Codex";
    case AgentKind::Claude:
        return "Claude Code";
    case AgentKind::Cursor:
        return "Cursor CLI";
    case AgentKind::OpenCode:
        return "OpenCode";
    case AgentKind::Antigravity:
        return "Antigravity";
    }
    return "Grok Build";
}

const char* agent_short_bin(AgentKind kind) {
    switch (kind) {
    case AgentKind::Grok:
        return "grok";
    case AgentKind::Codex:
        return "codex";
    case AgentKind::Claude:
        return "claude";
    case AgentKind::Cursor:
        return "cursor-agent";
    case AgentKind::OpenCode:
        return "opencode";
    case AgentKind::Antigravity:
        return "agy";
    }
    return "grok";
}

std::size_t agent_index(AgentKind kind) {
    for (std::size_t index = 0; index < agent_kind_count; ++index) {
        if (agent_kinds[index] == kind) {
            return index;
        }
    }
    return 0;
}

std::optional<GrokLaunchMode> parse_grok_launch_mode(std::string_view text) {
    const std::string lower = ascii_lower(trim_copy(text));
    if (lower == "run" || lower == "headless" || lower == "p" || lower == "single") {
        return GrokLaunchMode::Run;
    }
    if (lower == "interactive" || lower == "tui" || lower == "i") {
        return GrokLaunchMode::Interactive;
    }
    return std::nullopt;
}

const char* grok_launch_mode_str(GrokLaunchMode mode) { return mode == GrokLaunchMode::Run ? "run" : "interactive"; }

std::optional<TerminalHost> parse_terminal_host(std::string_view text) {
    const std::string lower = ascii_lower(trim_copy(text));
    if (lower.empty() || lower == "auto") {
        return TerminalHost::Auto;
    }
    if (lower == "terminal" || lower == "macos" || lower == "apple") {
        return TerminalHost::MacTerminal;
    }
    if (lower == "iterm" || lower == "iterm2") {
        return TerminalHost::ITerm;
    }
    if (lower == "linux" || lower == "xdg") {
        return TerminalHost::Linux;
    }
    if (lower == "windows" || lower == "cmd" || lower == "wt") {
        return TerminalHost::Windows;
    }
    return std::nullopt;
}

Result<std::filesystem::path> find_agent_bin(AgentKind agent, const std::string* override_path) {
    if (override_path != nullptr) {
        const std::string trimmed = trim_copy(*override_path);
        if (!trimmed.empty()) {
            const auto path = path_from_utf8(trimmed);
            std::error_code error;
            if (std::filesystem::is_regular_file(path, error) || which_cmd(trimmed)) {
                return path;
            }
            return Result<std::filesystem::path>::failure(std::string(agent_label(agent)) + " binary not found at " + trimmed);
        }
    }
    std::size_t count = 0;
    const char* const* names = bin_candidates(agent, count);
    for (std::size_t index = 0; index < count; ++index) {
        if (const auto found = which_cmd(names[index])) {
            return *found;
        }
    }
    if (const auto home = home_dir()) {
        std::vector<std::filesystem::path> known;
        switch (agent) {
        case AgentKind::Grok:
            known = {*home / ".grok" / "bin" / "grok", *home / ".local" / "bin" / "grok", *home / ".local" / "bin" / "agent"};
            break;
        case AgentKind::Codex:
            known = {*home / ".local" / "bin" / "codex", *home / ".npm-global" / "bin" / "codex"};
            break;
        case AgentKind::Claude:
            known = {*home / ".local" / "bin" / "claude", *home / ".npm-global" / "bin" / "claude"};
            break;
        case AgentKind::Cursor:
            known = {*home / ".local" / "bin" / "cursor-agent"};
            break;
        case AgentKind::OpenCode:
            known = {*home / ".opencode" / "bin" / "opencode", *home / ".local" / "bin" / "opencode"};
            break;
        case AgentKind::Antigravity:
            known = {*home / ".local" / "bin" / "agy", *home / ".local" / "bin" / "antigravity"};
            break;
        }
        std::error_code error;
        for (const auto& path : known) {
            if (std::filesystem::is_regular_file(path, error)) {
                return path;
            }
        }
    }
    return Result<std::filesystem::path>::failure(std::string(agent_label(agent)) + " (`" + agent_short_bin(agent) + "`) not found on PATH — install it or set `" +
                                                  agent_id(agent) + "_bin` in ~/.config/chaos/config.toml");
}

Result<std::filesystem::path> find_grok_bin(const std::string* override_path) { return find_agent_bin(AgentKind::Grok, override_path); }

Result<std::filesystem::path> write_prompt_file(std::string_view prompt) { return write_prompt_file_tagged(prompt, nullptr); }

Result<std::filesystem::path> write_prompt_file_tagged(std::string_view prompt, const std::string* tag) {
    const auto home = chaos_home();
    std::string trimmed_tag;
    if (tag != nullptr) {
        trimmed_tag = trim_copy(*tag);
    }
    const auto path = trimmed_tag.empty() ? home / "last-agent-prompt.md" : home / ("last-agent-prompt-" + trimmed_tag + ".md");
    auto wrote = write_text_file(path, prompt);
    if (!wrote) {
        return Result<std::filesystem::path>::failure(wrote.message());
    }
    (void)write_text_file(home / "last-agent-prompt.md", prompt);
    (void)write_text_file(home / "last-grok-prompt.md", prompt);
    return path;
}

std::string bootstrap_message(const std::filesystem::path& prompt_path) {
    return "Read the full match task at " + shell_path(prompt_path) +
           " and execute it completely (verify, bank, log attempts). Work only inside the LOCAL DECOMP REPOSITORY path stated at the top of that file. Do not ask me to paste the prompt.";
}

std::string with_repo_preamble(std::string_view prompt, const std::filesystem::path* repo) { return with_repo_preamble_ex(prompt, repo, nullptr); }

std::string with_repo_preamble_ex(std::string_view prompt, const std::filesystem::path* repo, const std::filesystem::path* primary) {
    if (repo == nullptr) {
        return "WARNING: No local decomp path is configured for this project.\n"
               "Set `local_repo` in projects.toml (or grok_default_repo in config.toml) so tools run in the right tree. Paths like src/ and tools/ may not resolve.\n"
               "\n"
               "======================================================================\n"
               "\n" +
               std::string(prompt);
    }
    std::error_code error;
    const auto absolute = std::filesystem::canonical(*repo, error);
    const auto shown = shell_path(error ? *repo : absolute);
    std::string isolation;
    if (primary != nullptr) {
        const auto primary_abs = std::filesystem::canonical(*primary, error);
        isolation = "This path is an **isolated git worktree** for this agent session (parallel agents each get their own dir so they do not share a branch).\n"
                    "PRIMARY CLONE (reference only — do NOT `git checkout` or commit here):\n" +
                    shell_path(error ? *primary : primary_abs) +
                    "\n"
                    "Create branches, commits, and run match/bank **only** inside the LOCAL path above. `extracted/` / `build/` may be symlinks into the primary.\n";
    }
    return "LOCAL DECOMP REPOSITORY (on this machine — work only inside this tree):\n" + shown +
           "\n"
           "Use this as the working directory for all tools (match, bank, …) and relative paths (src/, tools/, config/).\n" +
           isolation +
           "If this path is missing, recreate it with `git worktree add` from the primary clone — never switch the primary clone's branch for agent work.\n"
           "\n"
           "======================================================================\n"
           "\n" +
           std::string(prompt);
}

bool agent_isolate_worktrees_enabled() {
    if (const auto raw = env_var("CHAOS_AGENT_ISOLATE_WORKTREES")) {
        const std::string value = ascii_lower(trim_copy(*raw));
        return !(value == "0" || value == "false" || value == "no" || value == "off");
    }
    return load_user_config(chaos_home() / "config.toml").agent_isolate_worktrees;
}

std::string sanitize_worktree_slug(std::string_view tag) {
    std::string slug;
    for (char raw : tag) {
        const auto ch = static_cast<unsigned char>(raw);
        if (std::isalnum(ch) || ch == '-' || ch == '_') {
            slug.push_back(static_cast<char>(ch));
        } else {
            slug.push_back('-');
        }
    }
    while (!slug.empty() && slug.front() == '-') {
        slug.erase(slug.begin());
    }
    while (!slug.empty() && slug.back() == '-') {
        slug.pop_back();
    }
    if (slug.empty()) {
        return "solo";
    }
    if (slug.size() > 48) {
        slug.resize(48);
    }
    return slug;
}

Result<std::filesystem::path> prepare_agent_worktree(const std::filesystem::path& primary_in, const std::string* tag) {
    std::error_code error;
    const auto primary = std::filesystem::canonical(primary_in, error);
    if (error) {
        return Result<std::filesystem::path>::failure("primary local_repo not found: " + path_to_utf8(primary_in));
    }
    if (!is_git_work_tree(primary)) {
        return Result<std::filesystem::path>::failure("primary local_repo is not a git work tree: " + path_to_utf8(primary) +
                                                      " (set projects local_repo to the decomp clone)");
    }
    auto excluded = ensure_chaos_worktrees_excluded(primary);
    if (!excluded) {
        return Result<std::filesystem::path>::failure(excluded.message());
    }
    const auto root = primary / agent_worktree_dir;
    std::filesystem::create_directories(root, error);
    if (error) {
        return Result<std::filesystem::path>::failure("create " + path_to_utf8(root));
    }
    const std::string slug = sanitize_worktree_slug(tag != nullptr ? *tag : "solo");
    const auto worktree = root / ("chaos-agent-" + slug + "-" + std::to_string(process_id()) + "-" + std::to_string(now_millis()));
    if (std::filesystem::exists(worktree, error)) {
        return Result<std::filesystem::path>::failure("worktree path already exists: " + path_to_utf8(worktree));
    }
    const auto ran = run_command(git_program(), {"-C", path_to_utf8(primary), "worktree", "add", "--detach", path_to_utf8(worktree)}, nullptr, false);
    if (!ran.ok()) {
        return Result<std::filesystem::path>::failure("git worktree add --detach " + path_to_utf8(worktree) + " from " + path_to_utf8(primary) + " failed");
    }
    symlink_shared_dir(primary, worktree, "extracted");
    symlink_shared_dir(primary, worktree, "build");
    return worktree;
}

std::optional<std::filesystem::path> resolve_repo_cwd(const std::string* profile_local_repo, const std::string* config_default_repo, const std::string* load_input,
                                                      const std::filesystem::path* source_path) {
    for (const std::string* candidate : {profile_local_repo, config_default_repo}) {
        if (candidate == nullptr) {
            continue;
        }
        const std::string raw = trim_copy(*candidate);
        if (raw.empty()) {
            continue;
        }
        const auto expanded = expand_user_path(raw);
        std::error_code error;
        if (std::filesystem::is_directory(expanded, error)) {
            return expanded;
        }
    }
    return cwd_from_load_input(load_input, source_path);
}

std::optional<std::filesystem::path> cwd_from_load_input(const std::string* load_input, const std::filesystem::path* source_path) {
    if (source_path != nullptr) {
        std::error_code error;
        if (std::filesystem::is_directory(*source_path, error)) {
            return *source_path;
        }
        if (std::filesystem::is_regular_file(*source_path, error)) {
            return source_path->parent_path();
        }
    }
    if (load_input == nullptr) {
        return std::nullopt;
    }
    const std::string raw = trim_copy(*load_input);
    if (raw.empty() || raw.find("://") != std::string::npos || starts_with(raw, "git@")) {
        return std::nullopt;
    }
    const auto path = expand_user_path(raw);
    std::error_code error;
    if (std::filesystem::is_directory(path, error)) {
        return path;
    }
    if (std::filesystem::is_regular_file(path, error)) {
        return path.parent_path();
    }
    return std::nullopt;
}

std::string applescript_string(std::string_view text) {
    std::string out = "\"";
    for (char ch : text) {
        if (ch == '\\' || ch == '"') {
            out.push_back('\\');
            out.push_back(ch);
        } else {
            out.push_back(ch);
        }
    }
    out.push_back('"');
    return out;
}

std::string agent_shell_command(AgentKind agent, const std::filesystem::path& bin, const std::filesystem::path& prompt_path, const std::filesystem::path* cwd,
                                const std::vector<std::string>& extra_args, GrokLaunchMode grok_mode) {
    std::vector<std::string> work;
    if (cwd != nullptr) {
        work.push_back("cd " + shell_single_quote(shell_path(*cwd)));
    }
    const std::string boot = bootstrap_message(prompt_path);
    std::string cmd = shell_single_quote(shell_path(bin));
    auto append_extra = [&]() {
        for (const auto& arg : extra_args) {
            cmd.push_back(' ');
            cmd += shell_single_quote(arg);
        }
    };
    if (agent == AgentKind::Grok) {
        if (cwd != nullptr) {
            cmd += " --cwd " + shell_single_quote(shell_path(*cwd));
        }
        append_extra();
        if (grok_mode == GrokLaunchMode::Run) {
            cmd += " --prompt-file " + shell_single_quote(shell_path(prompt_path)) + " --verbatim";
            work.push_back(cmd);
            return join_strings(work, " && ") + "; status=$?; echo; echo '[chaos] agent exited '$status' — press return to close'; read _";
        }
        cmd += " --fullscreen --verbatim " + shell_single_quote(boot);
    } else if (agent == AgentKind::Codex) {
        if (cwd != nullptr) {
            cmd += " -C " + shell_single_quote(shell_path(*cwd));
        }
        append_extra();
        cmd.push_back(' ');
        cmd += shell_single_quote(boot);
    } else if (agent == AgentKind::Claude) {
        append_extra();
        if (cwd != nullptr) {
            cmd += " --add-dir " + shell_single_quote(shell_path(*cwd));
        }
        cmd.push_back(' ');
        cmd += shell_single_quote(boot);
    } else if (agent == AgentKind::Cursor) {
        if (!arg_present(extra_args, "--approve-mcps")) {
            cmd += " --approve-mcps";
        }
        if (!arg_present(extra_args, "--trust")) {
            cmd += " --trust";
        }
        append_extra();
        cmd.push_back(' ');
        cmd += shell_single_quote(boot);
    } else if (agent == AgentKind::OpenCode) {
        if (!arg_present(extra_args, "--auto")) {
            cmd += " --auto";
        }
        append_extra();
        cmd += " --prompt " + shell_single_quote(boot);
    } else {
        append_extra();
        if (cwd != nullptr) {
            cmd += " --add-dir " + shell_single_quote(shell_path(*cwd));
        }
        cmd += " --prompt-interactive " + shell_single_quote(boot);
    }
    work.push_back("exec " + cmd);
    return join_strings(work, " && ");
}

std::string grok_shell_command(const std::filesystem::path& bin, GrokLaunchMode mode, const std::filesystem::path& prompt_path, const std::filesystem::path* cwd,
                               const std::vector<std::string>& extra_args) {
    return agent_shell_command(AgentKind::Grok, bin, prompt_path, cwd, extra_args, mode);
}

Result<std::filesystem::path> write_run_script(std::string_view shell_cmd) { return write_run_script_tagged(shell_cmd, nullptr); }

Result<std::filesystem::path> write_run_script_tagged(std::string_view shell_cmd, const std::string* tag) {
    const auto home = chaos_home();
    std::string trimmed;
    if (tag != nullptr) {
        trimmed = trim_copy(*tag);
    }
    const auto path = trimmed.empty() ? home / "last-agent-run.command" : home / ("last-agent-run-" + trimmed + ".command");
    const std::string body = "#!/bin/zsh\n# Generated by chaos-viewer-cli — agent launch handoff\n" + std::string(shell_cmd) + "\n";
    auto wrote = write_text_file(path, body);
    if (!wrote) {
        return Result<std::filesystem::path>::failure(wrote.message());
    }
    chmod_runnable(path);
    if (!trimmed.empty()) {
        const auto untagged = home / "last-agent-run.command";
        (void)write_text_file(untagged, body);
        chmod_runnable(untagged);
    }
    return path;
}

Result<std::string> spawn_in_new_terminal(TerminalHost host, std::string_view shell_cmd) { return spawn_in_new_terminal_tagged(host, shell_cmd, nullptr); }

Result<std::string> spawn_in_new_terminal_tagged(TerminalHost host, std::string_view shell_cmd, const std::string* handoff_tag) {
    if (host == TerminalHost::Auto) {
        host = detect_host();
    }
    if (host == TerminalHost::MacTerminal || host == TerminalHost::ITerm) {
        return spawn_macos_terminal(shell_cmd, handoff_tag);
    }
    if (host == TerminalHost::Linux) {
        return spawn_linux_terminal(shell_cmd);
    }
    return spawn_windows_cmd(shell_cmd);
}

Result<LaunchReport> launch_agent(AgentKind agent, std::string_view prompt, const std::string* bin_override, std::optional<std::filesystem::path> repo_cwd,
                                  const std::vector<std::string>& extra_args, TerminalHost terminal, GrokLaunchMode grok_mode) {
    return launch_agent_tagged(agent, prompt, bin_override, std::move(repo_cwd), extra_args, terminal, grok_mode, nullptr);
}

Result<LaunchReport> launch_agent_tagged(AgentKind agent, std::string_view prompt, const std::string* bin_override, std::optional<std::filesystem::path> repo_cwd,
                                         const std::vector<std::string>& extra_args, TerminalHost terminal, GrokLaunchMode grok_mode, const std::string* handoff_tag) {
    if (trim_copy(prompt).empty()) {
        return Result<LaunchReport>::failure("prompt is empty");
    }
    auto bin = find_agent_bin(agent, bin_override);
    if (!bin) {
        return Result<LaunchReport>::failure(bin.message());
    }
    std::optional<std::filesystem::path> effective = repo_cwd;
    const std::filesystem::path* preamble_primary = nullptr;
    std::filesystem::path primary_keep;
    if (agent_isolate_worktrees_enabled() && repo_cwd) {
        auto worktree = prepare_agent_worktree(*repo_cwd, handoff_tag);
        if (!worktree) {
            return Result<LaunchReport>::failure(worktree.message());
        }
        primary_keep = *repo_cwd;
        preamble_primary = &primary_keep;
        effective = worktree.value();
    }
    const std::string body = with_repo_preamble_ex(prompt, effective ? &*effective : nullptr, preamble_primary);
    auto prompt_path = write_prompt_file_tagged(body, handoff_tag);
    if (!prompt_path) {
        return Result<LaunchReport>::failure(prompt_path.message());
    }
    const std::string shell = agent_shell_command(agent, bin.value(), prompt_path.value(), effective ? &*effective : nullptr, extra_args, grok_mode);
    auto host = spawn_in_new_terminal_tagged(terminal, shell, handoff_tag);
    if (!host) {
        return Result<LaunchReport>::failure(host.message());
    }
    LaunchReport report;
    report.agent = agent;
    report.grok_mode = grok_mode;
    report.prompt_path = prompt_path.value();
    report.repo_cwd = effective;
    report.terminal = host.value();
    report.bin = bin.value();
    return report;
}

}  // namespace chaos
