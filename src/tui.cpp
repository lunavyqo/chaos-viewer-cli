#include "chaos/tui.hpp"

#include "chaos/attempts.hpp"
#include "chaos/claims.hpp"
#include "chaos/clipboard.hpp"
#include "chaos/conventions.hpp"
#include "chaos/cpp_migrate.hpp"
#include "chaos/langmode.hpp"
#include "chaos/launch.hpp"
#include "chaos/load.hpp"
#include "chaos/modules.hpp"
#include "chaos/prioritize.hpp"
#include "chaos/projects.hpp"
#include "chaos/prompt.hpp"
#include "chaos/templates.hpp"
#include "chaos/tools.hpp"
#include "chaos/util.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <iostream>
#include <optional>
#include <sstream>
#include <unordered_set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#endif

namespace chaos {
namespace {

enum class Screen { Setup, Overview, Priorities, Prompt, Claims, Tools };
enum class WorkMode { Match, CppMigrate };
enum class MatchFilter { All, Unmatched, Matched };
enum class ToolsFilter { All, Category };

struct Key {
    enum class Code { Char, Up, Down, Left, Right, Enter, Esc, Backspace, Tab, BackTab, PageUp, PageDown, Home, End, None };
    Code code = Code::None;
    char ch = 0;
    bool shift = false;
    bool ctrl = false;
};

const char* screen_name(Screen screen) {
    switch (screen) {
    case Screen::Setup:
        return "Setup";
    case Screen::Overview:
        return "Overview";
    case Screen::Priorities:
        return "Priorities";
    case Screen::Prompt:
        return "Prompt";
    case Screen::Claims:
        return "Claims";
    case Screen::Tools:
        return "Tools";
    }
    return "Setup";
}

Screen loaded_screens[] = {Screen::Overview, Screen::Priorities, Screen::Prompt, Screen::Claims, Screen::Tools};

class Terminal {
public:
    Terminal() { open(); }
    ~Terminal() { close(); }
    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    [[nodiscard]] bool ok() const { return ok_; }
    [[nodiscard]] int rows() const { return rows_; }
    [[nodiscard]] int cols() const { return cols_; }
    void refresh_size();
    void present(const std::string& frame);
    [[nodiscard]] Key read_key();

private:
    void open();
    void close();
    bool ok_ = false;
    int rows_ = 24;
    int cols_ = 80;
#ifdef _WIN32
    HANDLE input_ = nullptr;
    HANDLE output_ = nullptr;
    DWORD input_mode_ = 0;
    DWORD output_mode_ = 0;
#else
    termios original_{};
#endif
};

void Terminal::refresh_size() {
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (GetConsoleScreenBufferInfo(output_, &info)) {
        rows_ = static_cast<int>(info.srWindow.Bottom) - static_cast<int>(info.srWindow.Top) + 1;
        cols_ = static_cast<int>(info.srWindow.Right) - static_cast<int>(info.srWindow.Left) + 1;
    }
#else
    winsize size{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_row > 0 && size.ws_col > 0) {
        rows_ = static_cast<int>(size.ws_row);
        cols_ = static_cast<int>(size.ws_col);
    }
#endif
    if (rows_ < 8) {
        rows_ = 24;
    }
    if (cols_ < 40) {
        cols_ = 80;
    }
}

void Terminal::open() {
#ifdef _WIN32
    input_ = GetStdHandle(STD_INPUT_HANDLE);
    output_ = GetStdHandle(STD_OUTPUT_HANDLE);
    if (input_ == nullptr || input_ == INVALID_HANDLE_VALUE || output_ == nullptr || output_ == INVALID_HANDLE_VALUE) {
        return;
    }
    if (GetConsoleMode(input_, &input_mode_) == FALSE || GetConsoleMode(output_, &output_mode_) == FALSE) {
        return;
    }
    SetConsoleMode(output_, output_mode_ | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    SetConsoleMode(input_, ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS | ENABLE_VIRTUAL_TERMINAL_INPUT);
    DWORD written = 0;
    const char* enter = "\033[?1049h\033[?25l";
    WriteFile(output_, enter, static_cast<DWORD>(std::char_traits<char>::length(enter)), &written, nullptr);
#else
    if (!isatty(STDIN_FILENO) || tcgetattr(STDIN_FILENO, &original_) != 0) {
        return;
    }
    termios raw = original_;
    raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) {
        return;
    }
    std::cout << "\033[?1049h\033[?25l" << std::flush;
#endif
    ok_ = true;
    refresh_size();
}

void Terminal::close() {
    if (!ok_) {
        return;
    }
#ifdef _WIN32
    DWORD written = 0;
    const char* leave = "\033[0m\033[?25h\033[?1049l";
    WriteFile(output_, leave, static_cast<DWORD>(std::char_traits<char>::length(leave)), &written, nullptr);
    SetConsoleMode(input_, input_mode_);
    SetConsoleMode(output_, output_mode_);
#else
    std::cout << "\033[0m\033[?25h\033[?1049l" << std::flush;
    tcsetattr(STDIN_FILENO, TCSANOW, &original_);
#endif
    ok_ = false;
}

void Terminal::present(const std::string& frame) {
#ifdef _WIN32
    DWORD written = 0;
    WriteFile(output_, frame.data(), static_cast<DWORD>(frame.size()), &written, nullptr);
#else
    std::cout << frame << std::flush;
#endif
}

Key Terminal::read_key() {
    Key key;
#ifdef _WIN32
    while (true) {
        INPUT_RECORD record{};
        DWORD read = 0;
        if (!ReadConsoleInputW(input_, &record, 1, &read) || read == 0) {
            return key;
        }
        if (record.EventType != KEY_EVENT || !record.Event.KeyEvent.bKeyDown) {
            continue;
        }
        const auto& event = record.Event.KeyEvent;
        key.shift = (event.dwControlKeyState & SHIFT_PRESSED) != 0;
        key.ctrl = (event.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        switch (event.wVirtualKeyCode) {
        case VK_UP:
            key.code = Key::Code::Up;
            return key;
        case VK_DOWN:
            key.code = Key::Code::Down;
            return key;
        case VK_LEFT:
            key.code = Key::Code::Left;
            return key;
        case VK_RIGHT:
            key.code = Key::Code::Right;
            return key;
        case VK_RETURN:
            key.code = Key::Code::Enter;
            return key;
        case VK_ESCAPE:
            key.code = Key::Code::Esc;
            return key;
        case VK_BACK:
            key.code = Key::Code::Backspace;
            return key;
        case VK_TAB:
            key.code = key.shift ? Key::Code::BackTab : Key::Code::Tab;
            return key;
        case VK_PRIOR:
            key.code = Key::Code::PageUp;
            return key;
        case VK_NEXT:
            key.code = Key::Code::PageDown;
            return key;
        case VK_HOME:
            key.code = Key::Code::Home;
            return key;
        case VK_END:
            key.code = Key::Code::End;
            return key;
        default:
            break;
        }
        const wchar_t ch = event.uChar.UnicodeChar;
        if (ch >= 32 && ch < 127) {
            key.code = Key::Code::Char;
            key.ch = static_cast<char>(ch);
            return key;
        }
    }
#else
    unsigned char ch = 0;
    if (read(STDIN_FILENO, &ch, 1) != 1) {
        return key;
    }
    if (ch == 3) {
        key.code = Key::Code::Char;
        key.ch = 'q';
        key.ctrl = true;
        return key;
    }
    if (ch == 127 || ch == 8) {
        key.code = Key::Code::Backspace;
        return key;
    }
    if (ch == '\r' || ch == '\n') {
        key.code = Key::Code::Enter;
        return key;
    }
    if (ch == '\t') {
        key.code = Key::Code::Tab;
        return key;
    }
    if (ch != 27) {
        key.code = Key::Code::Char;
        key.ch = static_cast<char>(ch);
        key.shift = ch >= 'A' && ch <= 'Z';
        return key;
    }
    pollfd fd{};
    fd.fd = STDIN_FILENO;
    fd.events = POLLIN;
    if (poll(&fd, 1, 20) <= 0) {
        key.code = Key::Code::Esc;
        return key;
    }
    unsigned char seq[8]{};
    const auto count = read(STDIN_FILENO, seq, sizeof(seq));
    if (count <= 0) {
        key.code = Key::Code::Esc;
        return key;
    }
    if (seq[0] == '[') {
        if (seq[1] == 'A') {
            key.code = Key::Code::Up;
        } else if (seq[1] == 'B') {
            key.code = Key::Code::Down;
        } else if (seq[1] == 'C') {
            key.code = Key::Code::Right;
        } else if (seq[1] == 'D') {
            key.code = Key::Code::Left;
        } else if (seq[1] == 'H') {
            key.code = Key::Code::Home;
        } else if (seq[1] == 'F') {
            key.code = Key::Code::End;
        } else if (seq[1] == 'Z') {
            key.code = Key::Code::BackTab;
        } else if (seq[1] == '5') {
            key.code = Key::Code::PageUp;
        } else if (seq[1] == '6') {
            key.code = Key::Code::PageDown;
        } else {
            key.code = Key::Code::Esc;
        }
        return key;
    }
    key.code = Key::Code::Esc;
    return key;
#endif
}

std::string clip(std::string text, int width) {
    if (width < 1) {
        return {};
    }
    if (static_cast<int>(text.size()) > width) {
        text.resize(static_cast<std::size_t>(width));
    }
    return text;
}

std::optional<std::filesystem::path> existing_dir(const char* env_key, const char* fallback) {
    if (const auto value = product_env(env_key)) {
        const auto path = path_from_utf8(trim_copy(*value));
        std::error_code error;
        if (std::filesystem::is_directory(path, error)) {
            return path;
        }
    }
    const auto local = path_from_utf8(fallback);
    std::error_code error;
    if (std::filesystem::is_directory(local, error)) {
        return local;
    }
    return std::nullopt;
}

struct App {
    HttpClient client;
    ProjectStore projects = ProjectStore::load();
    TemplateStore templates = TemplateStore::load();
    Screen screen = Screen::Setup;
    bool quit = false;
    bool help = false;
    bool setup_focus_list = true;
    bool searching = false;
    bool quick_edit = false;
    bool repo_edit = false;
    bool delete_confirm = false;
    bool agent_picker = false;
    bool model_picker = false;
    std::string status = "Project list · j/k enter · v convention · r local path · Shift+s save · d";
    std::string search;
    std::string edit;
    std::string prompt_text;
    std::string claims_status = "no session";
    std::size_t project_sel = 0;
    std::size_t list_sel = 0;
    std::size_t module_sel = 0;
    std::size_t tool_sel = 0;
    std::size_t agent_sel = 0;
    std::size_t model_sel = 0;
    std::size_t batch_slot = 0;
    int prompt_scroll = 0;
    int detail_scroll = 0;
    int list_scroll = 0;
    WorkMode work = WorkMode::Match;
    MatchFilter match_filter = MatchFilter::All;
    ModuleSort module_sort = ModuleSort::OpenDesc;
    PriorityMode priority = PriorityMode::Nearly;
    CppMigrateSort cpp_sort = CppMigrateSort::Name;
    ToolsFilter tools_filter = ToolsFilter::All;
    ToolCategory tool_category = ToolCategory::Core;
    bool near_miss = true;
    bool ghidra = true;
    std::optional<std::string> quick;
    std::optional<ChaosDb> db;
    std::optional<DataSource> source;
    std::optional<DetailCache> cache;
    std::optional<ClaimsSession> session = ClaimsSession::load();
    std::optional<std::string> local_repo;
    std::unordered_map<std::string, std::string> locked;
    std::unordered_set<std::string> phase1;
    std::vector<std::vector<std::string>> batches{{}};
    std::vector<std::string> visible;

    void on_key(const Key& key);
    [[nodiscard]] std::string frame(int rows, int cols);
    void load_from_profile(const ProjectProfile& profile);
    void load_explicit(const std::string* input, const std::string* repo, const std::string* branch);
    void refresh_claims();
    void rebuild();
    void rebuild_prompt();
    [[nodiscard]] PromptOptions options() const;
    [[nodiscard]] ProjectConfig project_config() const;
    [[nodiscard]] const ChaosFunction* selected() const;
    void move_list(int delta);
    void toggle_batch();
    void launch(AgentKind kind);
    void claim_ids(const std::vector<std::string>& ids);
};

const ChaosFunction* App::selected() const {
    if (!db || list_sel >= visible.size()) {
        return nullptr;
    }
    return db->find_by_id(visible[list_sel]);
}

ProjectConfig App::project_config() const {
    if (db && db->project) {
        return *db->project;
    }
    return {};
}

PromptOptions App::options() const {
    PromptOptions opts;
    opts.claims_session = session;
    opts.include_near_miss_draft = near_miss;
    opts.include_ghidra_draft = ghidra;
    opts.ghidra_dir = existing_dir("GHIDRA_DIR", "ghidra_out");
    opts.hexrays_dir = existing_dir("HEXRAYS_DIR", "hexrays_out");
    if (local_repo) {
        opts.local_repo = path_from_utf8(*local_repo);
    } else if (const auto repo = product_env("LOCAL_REPO")) {
        const auto path = path_from_utf8(trim_copy(*repo));
        std::error_code error;
        if (std::filesystem::is_directory(path, error)) {
            opts.local_repo = path;
        }
    }
    opts.provenance_model = templates.provenance_model();
    opts.provenance_reasoning = templates.provenance_reasoning();
    opts.provenance_harness = templates.provenance_harness();
    opts.quick_addition = quick;
    if (templates.default_id() == cpp_migrate_id || work == WorkMode::CppMigrate) {
        opts.cpp_migrate_phase = CppMigratePhase::Phase1SdkNamespaces;
    }
    return opts;
}

void App::rebuild() {
    visible.clear();
    if (!db) {
        return;
    }
    const std::string needle = ascii_lower(search);
    auto accept = [&](const ChaosFunction& function) {
        if (work == WorkMode::CppMigrate && !phase1.empty() && !is_layout_free_fn(function, phase1)) {
            return false;
        }
        if (work == WorkMode::Match) {
            if (match_filter == MatchFilter::Unmatched && function.matched) {
                return false;
            }
            if (match_filter == MatchFilter::Matched && !function.matched) {
                return false;
            }
        }
        if (!needle.empty() && !contains_ignore_ascii_case(function.name, needle) && !contains_ignore_ascii_case(function.module, needle) &&
            !contains_ignore_ascii_case(function.id, needle)) {
            return false;
        }
        return true;
    };
    if (screen == Screen::Priorities) {
        const auto rows = work == WorkMode::CppMigrate ? cpp_migrate_rows(db->functions, locked, phase1, cpp_sort) : priority_rows(db->functions, locked, priority);
        for (const auto* function : rows) {
            if (accept(*function)) {
                visible.push_back(function->id);
            }
        }
    } else {
        std::unordered_map<std::string, ModuleAgg> aggs;
        std::vector<std::string> modules;
        for (const auto& function : db->functions) {
            auto& agg = aggs[function.module];
            if (aggs[function.module].total == 0 && agg.total == 0) {
                modules.push_back(function.module);
            }
            ++agg.total;
            agg.bytes += function.size;
            if (function.matched) {
                ++agg.matched;
            }
        }
        std::vector<std::pair<std::string, ModuleAgg>> rows;
        for (const auto& name : modules) {
            rows.emplace_back(name, aggs[name]);
        }
        sort_modules(modules, rows, module_sort);
        std::optional<std::string> module;
        if (module_sel > 0 && module_sel <= modules.size()) {
            module = modules[module_sel - 1];
        }
        for (const auto& function : db->functions) {
            if (module && function.module != *module) {
                continue;
            }
            if (accept(function)) {
                visible.push_back(function.id);
            }
        }
    }
    if (!visible.empty() && list_sel >= visible.size()) {
        list_sel = visible.size() - 1;
    }
}

void App::rebuild_prompt() {
    rebuild();
    if (!db) {
        prompt_text.clear();
        return;
    }
    std::vector<FunctionPrompt> items;
    auto add = [&](const std::string& id) {
        const auto* function = db->find_by_id(id);
        if (function == nullptr) {
            return;
        }
        FunctionPrompt item;
        item.function = *function;
        if (cache) {
            auto detail = cache->load_function(client, function->module, function->name);
            if (detail && detail.value()) {
                item.detail = std::move(*detail.value());
            }
        }
        items.push_back(std::move(item));
    };
    if (batch_slot < batches.size() && !batches[batch_slot].empty()) {
        for (const auto& id : batches[batch_slot]) {
            add(id);
        }
    } else if (const auto* function = selected()) {
        add(function->id);
    }
    const auto project = project_config();
    const auto rendered = templates.render(templates.default_id(), project, items, options());
    prompt_text = rendered ? rendered.value() : rendered.message();
}

void App::refresh_claims() {
    if (!db) {
        return;
    }
    const std::string* api = db->project && db->project->claims_api ? &*db->project->claims_api : nullptr;
    const std::string* github = db->project && !db->project->github.empty() ? &db->project->github : nullptr;
    auto claims = load_claims(client, api, github);
    if (claims) {
        locked = merge_locked_map(db->functions, claims.value().first);
        claims_status = std::to_string(claims.value().first.size()) + (claims.value().second ? " live" : " offline");
    } else {
        claims_status = claims.message();
    }
}

void App::load_explicit(const std::string* input, const std::string* repo, const std::string* branch) {
    LoadRequest request;
    request.input = input;
    request.repo = repo;
    request.branch = branch;
    auto loaded = load_lagoon_db(client, request);
    if (!loaded) {
        status = loaded.message();
        return;
    }
    db = std::move(loaded.value().first);
    source = std::move(loaded.value().second);
    cache.reset();
    cache.emplace(details_base_from_source(*source));
    refresh_claims();
    screen = Screen::Overview;
    status = "Overview · " + db->project_name();
    rebuild();
}

void App::load_from_profile(const ProjectProfile& profile) {
    local_repo = profile.local_repo;
    std::string input;
    std::string repo;
    const bool github = profile.source.find("github.com/") != std::string::npos && profile.source.find("raw.githubusercontent.com") == std::string::npos &&
                        !ends_with(profile.source, ".json");
    const std::string* input_ptr = nullptr;
    const std::string* repo_ptr = nullptr;
    const std::string* branch_ptr = profile.branch ? &*profile.branch : nullptr;
    if (github) {
        repo = profile.source;
        repo_ptr = &repo;
    } else {
        input = profile.source;
        input_ptr = &input;
    }
    std::string preferred;
    const std::string* preferred_ptr = nullptr;
    if (profile.atlas_url) {
        preferred = *profile.atlas_url;
        preferred_ptr = &preferred;
    }
    LoadRequest request;
    request.input = input_ptr;
    request.repo = repo_ptr;
    request.branch = branch_ptr;
    request.preferred_atlas_url = preferred_ptr;
    auto loaded = load_lagoon_db(client, request);
    if (!loaded) {
        status = loaded.message();
        return;
    }
    db = std::move(loaded.value().first);
    source = std::move(loaded.value().second);
    cache.reset();
    cache.emplace(details_base_from_source(*source));
    refresh_claims();
    screen = Screen::Overview;
    status = "Loaded " + profile.id + " · " + db->project_name();
    rebuild();
}

void App::move_list(int delta) {
    rebuild();
    if (visible.empty()) {
        return;
    }
    const int next = static_cast<int>(list_sel) + delta;
    if (next < 0) {
        list_sel = visible.size() - 1;
    } else if (next >= static_cast<int>(visible.size())) {
        list_sel = 0;
    } else {
        list_sel = static_cast<std::size_t>(next);
    }
}

void App::toggle_batch() {
    const auto* function = selected();
    if (function == nullptr) {
        return;
    }
    const auto found = locked.find(function->id);
    if (found != locked.end()) {
        const std::string handle = session ? session->handle : std::string();
        if (!lock_is_mine(found->second, handle.empty() ? nullptr : &handle)) {
            status = "Locked by " + found->second;
            return;
        }
    }
    auto& slot = batches[batch_slot];
    const auto it = std::find(slot.begin(), slot.end(), function->id);
    if (it != slot.end()) {
        slot.erase(it);
        status = "Removed from batch " + std::to_string(batch_slot + 1);
        return;
    }
    if (slot.size() >= batch_max) {
        batches.insert(batches.begin() + static_cast<std::ptrdiff_t>(batch_slot + 1), {});
        ++batch_slot;
    }
    batches[batch_slot].push_back(function->id);
    status = "Batched " + function->name + " · slot " + std::to_string(batch_slot + 1);
}

void App::launch(AgentKind kind) {
    rebuild_prompt();
    if (trim_copy(prompt_text).empty()) {
        status = "Prompt is empty";
        return;
    }
    const std::string* override_bin = nullptr;
    std::optional<std::string> stored;
    if (kind == AgentKind::Grok) {
        stored = templates.config.grok_bin;
    } else if (kind == AgentKind::Codex) {
        stored = templates.config.codex_bin;
    } else if (kind == AgentKind::Claude) {
        stored = templates.config.claude_bin;
    } else if (kind == AgentKind::Cursor) {
        stored = templates.config.cursor_bin;
    } else if (kind == AgentKind::OpenCode) {
        stored = templates.config.opencode_bin;
    } else {
        stored = templates.config.antigravity_bin;
    }
    if (stored && !stored->empty()) {
        override_bin = &*stored;
    }
    const std::vector<std::string>* extra = &templates.config.grok_extra_args;
    if (kind == AgentKind::Codex) {
        extra = &templates.config.codex_extra_args;
    } else if (kind == AgentKind::Claude) {
        extra = &templates.config.claude_extra_args;
    } else if (kind == AgentKind::Cursor) {
        extra = &templates.config.cursor_extra_args;
    } else if (kind == AgentKind::OpenCode) {
        extra = &templates.config.opencode_extra_args;
    } else if (kind == AgentKind::Antigravity) {
        extra = &templates.config.antigravity_extra_args;
    }
    const std::string* profile_repo = local_repo ? &*local_repo : nullptr;
    const std::string* config_repo = templates.config.grok_default_repo ? &*templates.config.grok_default_repo : nullptr;
    const std::string* load_input = source ? &source->text : nullptr;
    auto cwd = resolve_repo_cwd(profile_repo, config_repo, load_input, nullptr);
    TerminalHost host = TerminalHost::Auto;
    if (templates.config.grok_terminal) {
        if (const auto parsed = parse_terminal_host(*templates.config.grok_terminal)) {
            host = *parsed;
        }
    }
    GrokLaunchMode mode = GrokLaunchMode::Interactive;
    if (templates.config.grok_mode) {
        if (const auto parsed = parse_grok_launch_mode(*templates.config.grok_mode)) {
            mode = *parsed;
        }
    }
    const std::string tag = "batch" + std::to_string(batch_slot + 1);
    auto report = launch_agent_tagged(kind, prompt_text, override_bin, std::move(cwd), *extra, host, mode, &tag);
    status = report ? std::string(agent_label(kind)) + " · " + report.value().terminal : report.message();
}

void App::claim_ids(const std::vector<std::string>& ids) {
    if (!db || !db->project || !db->project->claims_api || !session) {
        status = "Claims need a session and project.claimsApi";
        return;
    }
    ClaimsClient api(client, *db->project->claims_api);
    int locked_count = 0;
    for (const auto& id : ids) {
        const auto* function = db->find_by_id(id);
        if (function == nullptr) {
            continue;
        }
        const std::string note = "lagoon tui";
        auto response = api.try_lock(*session, function->module, function->addr, function->addr + function->size, &note);
        if (response) {
            ++locked_count;
        }
    }
    refresh_claims();
    status = "Claimed " + std::to_string(locked_count) + " function(s)";
}

void App::on_key(const Key& key) {
    const char lower = key.ch >= 'A' && key.ch <= 'Z' ? static_cast<char>(key.ch - 'A' + 'a') : key.ch;
    if (key.ctrl && (lower == 'c' || lower == 'q')) {
        quit = true;
        return;
    }
    if (help) {
        if (key.code == Key::Code::Esc || key.code == Key::Code::Enter || lower == '?' || lower == 'q') {
            help = false;
            status = lower == 'q' ? "Help closed · press q again to quit" : "Help closed";
        }
        return;
    }
    if (agent_picker) {
        if (key.code == Key::Code::Esc || lower == 'q') {
            agent_picker = false;
            status = "Agent picker closed";
        } else if (key.code == Key::Code::Up || lower == 'k') {
            agent_sel = agent_sel == 0 ? agent_kind_count - 1 : agent_sel - 1;
        } else if (key.code == Key::Code::Down || lower == 'j') {
            agent_sel = (agent_sel + 1) % agent_kind_count;
        } else if (lower >= '1' && lower <= '4') {
            agent_sel = static_cast<std::size_t>(lower - '1');
        } else if (lower == 'd' || key.ch == '*') {
            const auto id = agent_id(agent_kinds[agent_sel]);
            if (templates.set_default_agent(id)) {
                status = std::string("Default agent ") + id;
            }
        } else if (key.code == Key::Code::Enter) {
            const auto kind = agent_kinds[agent_sel];
            agent_picker = false;
            launch(kind);
        }
        return;
    }
    if (model_picker) {
        if (key.code == Key::Code::Esc || lower == 'q') {
            model_picker = false;
        } else if (key.code == Key::Code::Up || lower == 'k') {
            model_sel = model_sel == 0 ? provenance_model_count - 1 : model_sel - 1;
        } else if (key.code == Key::Code::Down || lower == 'j') {
            model_sel = (model_sel + 1) % provenance_model_count;
        } else if (key.code == Key::Code::PageUp) {
            model_sel = model_sel > 5 ? model_sel - 5 : 0;
        } else if (key.code == Key::Code::PageDown) {
            model_sel = std::min(provenance_model_count - 1, model_sel + 5);
        } else if (key.code == Key::Code::Home) {
            model_sel = 0;
        } else if (key.code == Key::Code::End) {
            model_sel = provenance_model_count - 1;
        } else if (key.code == Key::Code::Enter) {
            auto saved = templates.set_provenance_model(provenance_models[model_sel].slug);
            status = saved ? "Model " + saved.value() : saved.message();
            model_picker = false;
            rebuild_prompt();
        }
        return;
    }
    auto edit_key = [&](std::string& buffer, bool& active, auto commit) {
        if (key.code == Key::Code::Esc) {
            active = false;
            status = "Edit cancelled";
        } else if (key.code == Key::Code::Enter) {
            active = false;
            commit();
        } else if (key.code == Key::Code::Backspace && !buffer.empty()) {
            buffer.pop_back();
        } else if (key.code == Key::Code::Char && !key.ctrl) {
            buffer.push_back(key.ch);
        }
    };
    if (searching) {
        edit_key(search, searching, [&] { status = search.empty() ? "Search cleared" : "Filter: " + search; });
        if (key.code == Key::Code::Esc) {
            search.clear();
        }
        rebuild();
        return;
    }
    if (quick_edit) {
        if (!quick) {
            quick = "";
        }
        edit_key(*quick, quick_edit, [&] {
            if (quick && trim_copy(*quick).empty()) {
                quick.reset();
            }
            rebuild_prompt();
            status = "Quick addition updated";
        });
        return;
    }
    if (repo_edit) {
        edit_key(edit, repo_edit, [&] {
            if (project_sel < projects.projects.size()) {
                auto profile = projects.projects[project_sel];
                if (trim_copy(edit).empty() || trim_copy(edit) == "-") {
                    profile.local_repo.reset();
                } else {
                    const auto path = expand_user_path(edit);
                    std::error_code error;
                    if (!std::filesystem::is_directory(path, error)) {
                        status = "Not a directory: " + edit;
                        return;
                    }
                    profile.local_repo = path_to_utf8(path);
                    local_repo = profile.local_repo;
                }
                if (projects.upsert(profile)) {
                    status = profile.local_repo ? "local_repo " + *profile.local_repo : "local_repo cleared";
                }
            }
        });
        return;
    }
    if (delete_confirm) {
        if (lower == 'y' || key.code == Key::Code::Enter) {
            if (project_sel < projects.projects.size()) {
                const auto id = projects.projects[project_sel].id;
                auto removed = projects.remove(id);
                status = removed && removed.value() ? "Removed " + id : "Delete failed";
            }
            delete_confirm = false;
        } else {
            delete_confirm = false;
            status = "Delete cancelled";
        }
        return;
    }
    if (lower == '?') {
        help = true;
        return;
    }
    if (screen == Screen::Setup) {
        if (key.code == Key::Code::Esc) {
            setup_focus_list = true;
            status = "Project list";
            return;
        }
        if (key.code == Key::Code::Tab) {
            setup_focus_list = !setup_focus_list;
            return;
        }
        if (setup_focus_list && (key.code == Key::Code::Up || lower == 'k')) {
            if (!projects.projects.empty()) {
                project_sel = project_sel == 0 ? projects.projects.size() - 1 : project_sel - 1;
            }
            return;
        }
        if (setup_focus_list && (key.code == Key::Code::Down || lower == 'j')) {
            if (!projects.projects.empty()) {
                project_sel = (project_sel + 1) % projects.projects.size();
            }
            return;
        }
        if (setup_focus_list && lower == 'v' && project_sel < projects.projects.size()) {
            auto profile = projects.projects[project_sel];
            profile.convention = cycle_convention(profile.convention);
            if (projects.upsert(profile)) {
                status = profile.id + " convention " + convention_label(profile.convention);
            }
            return;
        }
        if (setup_focus_list && lower == 'r' && !key.shift) {
            edit = project_sel < projects.projects.size() && projects.projects[project_sel].local_repo ? *projects.projects[project_sel].local_repo : "";
            repo_edit = true;
            status = "Local repo path · enter saves · - clears";
            return;
        }
        if (setup_focus_list && lower == 'd' && !key.shift) {
            delete_confirm = true;
            status = "Delete project? y/n";
            return;
        }
        if (lower == 's' && key.shift) {
            if (projects.save()) {
                status = "Saved " + path_to_utf8(projects.path);
            }
            return;
        }
        if (key.code == Key::Code::Enter && setup_focus_list && project_sel < projects.projects.size()) {
            const auto id = projects.projects[project_sel].id;
            (void)projects.set_active(&id);
            load_from_profile(projects.projects[project_sel]);
            return;
        }
    }
    if (lower == 'q') {
        quit = true;
        return;
    }
    if (lower == 'p') {
        projects.reload();
        screen = Screen::Setup;
        setup_focus_list = true;
        status = "Project list · j/k enter · v convention · r local path · Shift+s save · d";
        return;
    }
    if (key.code == Key::Code::Esc) {
        if (screen != Screen::Overview) {
            screen = Screen::Overview;
        }
        status = "Overview";
        rebuild();
        return;
    }
    if (key.code == Key::Code::Tab || key.code == Key::Code::BackTab) {
        int index = 0;
        for (int i = 0; i < 5; ++i) {
            if (loaded_screens[i] == screen) {
                index = i;
            }
        }
        index = key.code == Key::Code::Tab ? (index + 1) % 5 : (index + 4) % 5;
        screen = loaded_screens[index];
        if (screen == Screen::Prompt) {
            rebuild_prompt();
        } else {
            rebuild();
        }
        status = screen_name(screen);
        return;
    }
    if (lower == '1') {
        screen = Screen::Overview;
        status = "Overview";
        rebuild();
        return;
    }
    if (lower == '2') {
        screen = Screen::Priorities;
        rebuild();
        status = std::string("Priorities · ") + (work == WorkMode::Match ? priority_mode_label(priority) : cpp_migrate_sort_label(cpp_sort));
        return;
    }
    if (lower == '3') {
        screen = Screen::Prompt;
        rebuild_prompt();
        status = "Prompt";
        return;
    }
    if (lower == '4') {
        screen = Screen::Claims;
        status = "Claims · " + claims_status;
        return;
    }
    if (lower == '5') {
        screen = Screen::Tools;
        status = "Tools";
        return;
    }
    if (key.ch == '/') {
        searching = true;
        screen = Screen::Overview;
        status = "Search";
        return;
    }
    if (lower == 'c' && !key.shift) {
        rebuild_prompt();
        auto copied = copy_text(prompt_text);
        status = copied ? "Copied prompt" : copied.message();
        return;
    }
    if (lower == 'g' && screen == Screen::Prompt) {
        if (key.shift || key.ch == 'G') {
            agent_picker = true;
            status = "Agent · j/k enter · d default";
        } else {
            AgentKind kind = AgentKind::Grok;
            if (templates.config.default_agent) {
                if (const auto parsed = parse_agent_kind(*templates.config.default_agent)) {
                    kind = *parsed;
                }
            }
            launch(kind);
        }
        return;
    }
    if (key.ch == ',' || key.ch == '<') {
        batch_slot = batch_slot == 0 ? batches.size() - 1 : batch_slot - 1;
        status = "Batch slot " + std::to_string(batch_slot + 1);
        return;
    }
    if (key.ch == '.' || key.ch == '>') {
        batch_slot = (batch_slot + 1) % batches.size();
        status = "Batch slot " + std::to_string(batch_slot + 1);
        return;
    }
    if (key.ch == '+' || key.ch == '=') {
        batches.insert(batches.begin() + static_cast<std::ptrdiff_t>(batch_slot + 1), {});
        ++batch_slot;
        status = "New batch slot " + std::to_string(batch_slot + 1);
        return;
    }
    if (lower == 'l' && key.shift) {
        if (const auto* function = selected()) {
            claim_ids({function->id});
        }
        return;
    }
    if (lower == 'a' && key.shift && screen != Screen::Prompt) {
        std::vector<std::string> ids;
        for (const auto& slot : batches) {
            ids.insert(ids.end(), slot.begin(), slot.end());
        }
        claim_ids(ids);
        return;
    }
    if ((lower == 'b' && key.shift) || (key.code == Key::Code::Backspace && key.shift)) {
        batches = {{}};
        batch_slot = 0;
        status = "Batches cleared";
        return;
    }
    if (lower == 'b' && !key.shift) {
        toggle_batch();
        return;
    }
    if (lower == 'u') {
        if (source) {
            LoadRequest request;
            request.input = source->kind == DataSourceKind::Path ? &source->text : nullptr;
            request.repo = source->kind == DataSourceKind::Url ? &source->text : nullptr;
            request.fresh = true;
            auto loaded = load_lagoon_db(client, request);
            if (loaded) {
                db = std::move(loaded.value().first);
                source = std::move(loaded.value().second);
                cache.reset();
                cache.emplace(details_base_from_source(*source));
                refresh_claims();
                rebuild();
                status = "Updated atlas";
            } else {
                status = loaded.message();
            }
        }
        return;
    }
    if (lower == 'r' && !key.shift && screen != Screen::Setup) {
        refresh_claims();
        rebuild();
        status = screen == Screen::Tools ? "Tools" : "Claims refreshed · " + claims_status;
        return;
    }
    if (screen == Screen::Claims && lower == 'i') {
        if (db && db->project && db->project->claims_api) {
            ClaimsClient api(client, *db->project->claims_api);
            auto exchanged = session_from_gh_cli(api);
            if (exchanged) {
                session = exchanged.value();
                (void)save_auth(*session, &*db->project->claims_api, {});
                status = "Signed in as " + session->handle;
            } else {
                status = exchanged.message();
            }
        } else {
            status = "No claimsApi";
        }
        return;
    }
    if (screen == Screen::Claims && lower == 'o') {
        (void)clear_saved_auth();
        session.reset();
        status = "Signed out";
        return;
    }
    if (screen == Screen::Claims && (lower == 'y' || lower == 'x') && session && db && db->project && db->project->claims_api) {
        ClaimsClient api(client, *db->project->claims_api);
        const auto mine = load_my_claims();
        int count = 0;
        for (const auto& claim : mine) {
            auto response = lower == 'y' ? api.renew(*session, claim.id) : api.release(*session, claim.id);
            if (response) {
                ++count;
            }
        }
        status = (lower == 'y' ? "Renewed " : "Released ") + std::to_string(count);
        return;
    }
    if (screen == Screen::Priorities && lower == 'n' && !key.shift) {
        if (work == WorkMode::Match) {
            priority = cycle_priority_mode(priority);
            status = std::string("Priority: ") + priority_mode_label(priority);
        } else {
            cpp_sort = cycle_cpp_migrate_sort(cpp_sort);
            status = std::string("C++ migrate sort: ") + cpp_migrate_sort_label(cpp_sort);
        }
        rebuild();
        return;
    }
    if (lower == 'w' && key.shift && db) {
        work = work == WorkMode::Match ? WorkMode::CppMigrate : WorkMode::Match;
        if (work == WorkMode::CppMigrate && local_repo) {
            auto symbols = phase1_symbol_set(path_from_utf8(*local_repo));
            phase1 = symbols ? symbols.value() : std::unordered_set<std::string>{};
            if (!symbols) {
                status = symbols.message();
                rebuild();
                return;
            }
        }
        status = work == WorkMode::Match ? "Work mode match" : "Work mode C++ migrate";
        rebuild();
        return;
    }
    if (screen == Screen::Tools && lower == 'n') {
        if (tools_filter == ToolsFilter::All) {
            tools_filter = ToolsFilter::Category;
            tool_category = ToolCategory::Core;
        } else {
            const auto next = cycle_tool_category(tool_category);
            if (tool_category == ToolCategory::Optional && next == ToolCategory::Core) {
                tools_filter = ToolsFilter::All;
            } else {
                tool_category = next;
            }
        }
        tool_sel = 0;
        return;
    }
    if (screen == Screen::Tools && (lower == 'h' || key.code == Key::Code::Left || lower == 'l' || key.code == Key::Code::Right)) {
        const int delta = (lower == 'h' || key.code == Key::Code::Left) ? -1 : 1;
        const auto indices = filtered_tool_indices(tools_filter == ToolsFilter::All ? nullptr : &tool_category);
        if (!indices.empty()) {
            const int next = static_cast<int>(tool_sel) + delta;
            tool_sel = next < 0 ? indices.size() - 1 : static_cast<std::size_t>(next) % indices.size();
        }
        return;
    }
    if (screen == Screen::Tools && (key.code == Key::Code::PageUp || key.code == Key::Code::PageDown)) {
        const int delta = key.code == Key::Code::PageUp ? -5 : 5;
        const auto indices = filtered_tool_indices(tools_filter == ToolsFilter::All ? nullptr : &tool_category);
        if (!indices.empty()) {
            int next = static_cast<int>(tool_sel) + delta;
            if (next < 0) {
                next = 0;
            }
            if (next >= static_cast<int>(indices.size())) {
                next = static_cast<int>(indices.size()) - 1;
            }
            tool_sel = static_cast<std::size_t>(next);
        }
        return;
    }
    if (screen == Screen::Overview && lower == 'm' && !key.shift) {
        match_filter = match_filter == MatchFilter::All ? MatchFilter::Unmatched : match_filter == MatchFilter::Unmatched ? MatchFilter::Matched : MatchFilter::All;
        status = match_filter == MatchFilter::All ? "Filter all" : match_filter == MatchFilter::Unmatched ? "Filter unmatched" : "Filter matched";
        rebuild();
        return;
    }
    if (screen == Screen::Overview && lower == 's' && !key.shift) {
        module_sort = cycle_module_sort(module_sort);
        status = std::string("Module sort ") + module_sort_label(module_sort);
        rebuild();
        return;
    }
    if (key.code == Key::Code::Up || lower == 'k') {
        move_list(-1);
        return;
    }
    if (key.code == Key::Code::Down || lower == 'j') {
        move_list(1);
        return;
    }
    if (lower == 'a' && !key.shift && screen == Screen::Prompt) {
        quick_edit = true;
        if (!quick) {
            quick = "";
        }
        status = "Quick addition";
        return;
    }
    if (lower == 'd' && !key.shift && screen == Screen::Prompt) {
        near_miss = !near_miss;
        rebuild_prompt();
        status = near_miss ? "Near-miss drafts on" : "Near-miss drafts off";
        return;
    }
    if (lower == 'h' && !key.shift && screen == Screen::Prompt) {
        ghidra = !ghidra;
        rebuild_prompt();
        status = ghidra ? "Decompiler drafts on" : "Decompiler drafts off";
        return;
    }
    if (lower == 'm' && screen == Screen::Prompt) {
        model_picker = true;
        if (const auto index = provenance_model_index(templates.provenance_model())) {
            model_sel = *index;
        }
        return;
    }
    if (lower == 'y' && screen == Screen::Prompt) {
        auto next = templates.cycle_provenance_reasoning(1);
        status = next ? "Reasoning " + next.value() : next.message();
        rebuild_prompt();
        return;
    }
    if (lower == 'w' && !key.shift && screen == Screen::Prompt) {
        auto next = templates.cycle_provenance_harness(1);
        status = next ? "Harness " + next.value() : next.message();
        rebuild_prompt();
        return;
    }
    if (screen == Screen::Overview && (key.code == Key::Code::Left || (lower == 'h' && !key.shift))) {
        module_sel = module_sel == 0 ? 0 : module_sel - 1;
        rebuild();
        return;
    }
    if (screen == Screen::Overview && (key.code == Key::Code::Right || (lower == 'l' && !key.shift))) {
        ++module_sel;
        rebuild();
        return;
    }
    if (key.code == Key::Code::Enter) {
        screen = Screen::Prompt;
        rebuild_prompt();
        status = "Prompt";
        return;
    }
    if (screen == Screen::Prompt && lower == 't') {
        const int delta = key.shift ? -1 : 1;
        const auto id = templates.cycle_id(templates.default_id(), delta);
        if (templates.set_default(id)) {
            status = "Template " + id;
            rebuild_prompt();
        }
        return;
    }
    if (screen == Screen::Prompt && lower == 'n') {
        auto created = templates.create_from_builtin("my-copy", nullptr);
        status = created ? "Created " + path_to_utf8(created.value()) : created.message();
        templates.reload();
        return;
    }
    if (screen == Screen::Prompt && lower == 'e') {
        auto path = templates.editable_path(templates.default_id());
        if (!path) {
            status = path.message();
            return;
        }
        auto opened = open_in_editor(path.value());
        templates.reload();
        status = opened ? "Edited template" : opened.message();
        return;
    }
    if (screen == Screen::Prompt && key.code == Key::Code::PageUp) {
        prompt_scroll = std::max(0, prompt_scroll - 8);
        return;
    }
    if (screen == Screen::Prompt && key.code == Key::Code::PageDown) {
        prompt_scroll += 8;
        return;
    }
    if (key.code == Key::Code::PageUp || key.ch == '[') {
        detail_scroll = std::max(0, detail_scroll - 5);
        return;
    }
    if (key.code == Key::Code::PageDown || key.ch == ']') {
        detail_scroll += 5;
        return;
    }
}

std::string App::frame(int rows, int cols) {
    rebuild();
    std::vector<std::string> lines;
    const std::string project = db ? db->project_name() : "no atlas";
    const std::string work_label = work == WorkMode::Match ? "MATCH" : "CPP";
    lines.push_back(" lagoon  " + std::string(screen_name(screen)) + "  " + project + "  " + work_label + "  " + templates.default_id());
    lines.push_back(std::string(static_cast<std::size_t>(std::max(cols, 1)), '-'));
    if (help) {
        lines.emplace_back("? help   q quit   p projects   1 overview  2 priorities  3 prompt  4 claims  5 tools");
        lines.emplace_back("j/k move   enter prompt   / search   b batch   , . slots   + new slot   g launch   G agents");
        lines.emplace_back("Prompt: a quick   d near-miss   h decompiler   m model   y reasoning   w harness   t template");
        lines.emplace_back("Shift+w work mode   Shift+l claim   Shift+a claim batches   c copy   u update   r refresh");
    } else if (agent_picker) {
        for (std::size_t index = 0; index < agent_kind_count; ++index) {
            lines.push_back((index == agent_sel ? "> " : "  ") + std::string(agent_label(agent_kinds[index])));
        }
    } else if (model_picker) {
        const std::size_t start = model_sel > 4 ? model_sel - 4 : 0;
        for (std::size_t index = start; index < provenance_model_count && index < start + 12; ++index) {
            lines.push_back((index == model_sel ? "> " : "  ") + std::string(provenance_models[index].label) + "  " + provenance_models[index].slug);
        }
    } else if (screen == Screen::Setup) {
        if (!projects.load_error.empty()) {
            lines.push_back(projects.load_error);
        } else if (projects.projects.empty()) {
            lines.emplace_back("No saved projects.  lagoon projects add <id> --source <path|url>");
        }
        for (std::size_t index = 0; index < projects.projects.size(); ++index) {
            const auto& profile = projects.projects[index];
            const char* mark = projects.active_id && *projects.active_id == profile.id ? "*" : " ";
            lines.push_back(std::string(index == project_sel ? ">" : " ") + mark + " " + profile.id + "  [" + convention_label(profile.convention) + "]  " +
                            profile.source);
        }
        if (repo_edit) {
            lines.push_back("local repo: " + edit);
        }
    } else if (screen == Screen::Prompt) {
        std::vector<std::string> body;
        std::size_t start = 0;
        while (start <= prompt_text.size()) {
            auto end = prompt_text.find('\n', start);
            body.push_back(prompt_text.substr(start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
        if (prompt_scroll > static_cast<int>(body.size())) {
            prompt_scroll = static_cast<int>(body.size());
        }
        for (std::size_t index = static_cast<std::size_t>(prompt_scroll); index < body.size(); ++index) {
            lines.push_back(body[index]);
        }
    } else if (screen == Screen::Tools) {
        const auto indices = filtered_tool_indices(tools_filter == ToolsFilter::All ? nullptr : &tool_category);
        const auto& cards = tool_cards();
        lines.push_back(std::string("filter ") + (tools_filter == ToolsFilter::All ? "all" : tool_category_label(tool_category)));
        if (tool_sel >= indices.size() && !indices.empty()) {
            tool_sel = indices.size() - 1;
        }
        for (std::size_t index = 0; index < indices.size(); ++index) {
            const auto& card = cards[indices[index]];
            std::string present = "missing";
            if (local_repo) {
                present = tool_present(path_from_utf8(*local_repo), card) ? "present" : "missing";
            }
            lines.push_back(std::string(index == tool_sel ? "> " : "  ") + card.name + "  [" + tool_category_label(card.category) + "]  " + present + "  " +
                            card.summary);
        }
    } else if (screen == Screen::Claims) {
        lines.push_back(session ? "handle " + session->handle : "no session");
        lines.push_back(claims_status);
        lines.emplace_back("i sign in   o sign out   y renew   x release   Shift+l claim   Shift+a claim batches");
        for (const auto& id : visible) {
            const auto found = locked.find(id);
            if (found != locked.end()) {
                lines.push_back(id + "  " + found->second);
            }
        }
    } else {
        const std::size_t window = static_cast<std::size_t>(std::max(rows - 6, 1));
        if (list_sel < static_cast<std::size_t>(std::max(list_scroll, 0))) {
            list_scroll = static_cast<int>(list_sel);
        }
        if (list_sel >= static_cast<std::size_t>(list_scroll) + window) {
            list_scroll = static_cast<int>(list_sel + 1 - window);
        }
        if (visible.empty()) {
            lines.emplace_back(db ? "No functions in this view" : "Load a project with p");
        }
        for (std::size_t index = static_cast<std::size_t>(std::max(list_scroll, 0)); index < visible.size() && index < static_cast<std::size_t>(list_scroll) + window;
             ++index) {
            const auto* function = db->find_by_id(visible[index]);
            if (function == nullptr) {
                continue;
            }
            const auto lock = locked.find(function->id);
            const char* flag = function->matched ? "M" : lock != locked.end() ? "L" : function->div ? "N" : "U";
            lines.push_back(std::string(index == list_sel ? ">" : " ") + "[" + flag + "] " + function->name + "  " + function->module + "  0x" +
                            format_hex_pad(function->addr, 8) + "  " + format_u64(function->size) + "B");
        }
        if (const auto* function = selected()) {
            lines.push_back(function->id + "  " + (function->author ? *function->author : std::string("no author")));
            if (function->match_provenance) {
                lines.push_back(function->match_provenance->summary());
            }
            std::optional<std::filesystem::path> repo_path;
            if (local_repo) {
                repo_path = path_from_utf8(*local_repo);
            }
            const auto attempts = AttemptLog::load_from_local_repo(repo_path ? &*repo_path : nullptr);
            for (const auto& line : attempts.format_tree_lines(function->id, 6)) {
                lines.push_back(line);
            }
        }
    }
    const auto slot = batches[batch_slot];
    lines.push_back("batch " + std::to_string(batch_slot + 1) + "/" + std::to_string(batches.size()) + "  " + std::to_string(slot.size()) + " fn  " + status);
    lines.push_back("?/q  p projects  tab screens  j/k  enter  /  b  g  c");
    std::ostringstream out;
    out << "\033[2J\033[H\033[48;5;234m\033[38;5;252m";
    int row = 0;
    for (const auto& line : lines) {
        if (row >= rows) {
            break;
        }
        out << "\033[" << (row + 1) << ";1H" << clip(line, cols);
        ++row;
    }
    out << "\033[0m";
    return out.str();
}

}  // namespace

int run_tui(const std::string* input, const std::string* repo, const std::string* branch, const std::string* project) {
    auto client = build_client();
    if (!client) {
        fmt::print(stderr, "{}\n", client.message());
        return 1;
    }
    Terminal terminal;
    if (!terminal.ok()) {
        fmt::print(stderr, "lagoon tui needs an interactive terminal\n");
        return 1;
    }
    App app;
    app.client = std::move(client.value());
    if (app.session) {
        app.claims_status = app.session->handle;
    }
    if (project != nullptr && !project->empty()) {
        if (const auto* profile = app.projects.get(*project)) {
            app.load_from_profile(*profile);
        } else {
            app.status = "Unknown project " + *project;
        }
    } else if ((input != nullptr && !input->empty()) || (repo != nullptr && !repo->empty())) {
        app.load_explicit(input, repo, branch);
    } else if (app.projects.active_id) {
        if (const auto* profile = app.projects.get(*app.projects.active_id)) {
            if (const auto index = app.projects.index_of(profile->id)) {
                app.project_sel = *index;
            }
        }
    }
    while (!app.quit) {
        terminal.refresh_size();
        terminal.present(app.frame(terminal.rows(), terminal.cols()));
        app.on_key(terminal.read_key());
    }
    return 0;
}

}  // namespace chaos
