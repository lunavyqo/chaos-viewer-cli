#include "chaos/util.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>

#ifndef _WIN32
#include <fcntl.h>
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

bool is_ascii_space(unsigned char value) { return value == ' ' || value == '\t' || value == '\n' || value == '\r'; }

}  // namespace

std::string trim_copy(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() && is_ascii_space(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && is_ascii_space(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string trim_end_copy(std::string_view text) {
    std::size_t end = text.size();
    while (end > 0 && is_ascii_space(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(0, end));
}

bool iequals(std::string_view lhs, std::string_view rhs) {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        const auto a = static_cast<unsigned char>(lhs[i]);
        const auto b = static_cast<unsigned char>(rhs[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

std::string ascii_lower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char ch : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

bool contains_ignore_ascii_case(std::string_view haystack, std::string_view needle_lower) {
    if (needle_lower.empty()) {
        return true;
    }
    if (needle_lower.size() > haystack.size()) {
        return false;
    }
    for (std::size_t i = 0; i + needle_lower.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle_lower.size(); ++j) {
            const auto hay = static_cast<unsigned char>(haystack[i + j]);
            if (std::tolower(hay) != static_cast<unsigned char>(needle_lower[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

bool starts_with(std::string_view text, std::string_view prefix) { return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix; }

bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::filesystem::path path_from_utf8(std::string_view text) {
#ifdef _WIN32
    if (text.empty()) {
        return {};
    }
    const auto length = static_cast<int>(text.size());
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0);
    if (needed <= 0) {
        return std::filesystem::path(std::string(text));
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), length, wide.data(), needed);
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(std::string(text));
#endif
}

std::string path_to_utf8(const std::filesystem::path& path) {
#ifdef _WIN32
    const std::wstring wide = path.wstring();
    if (wide.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return path.string();
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
#else
    return path.string();
#endif
}

std::optional<std::filesystem::path> home_dir() {
    if (const auto home = env_var("HOME")) {
        return path_from_utf8(*home);
    }
    if (const auto profile = env_var("USERPROFILE")) {
        return path_from_utf8(*profile);
    }
    return std::nullopt;
}

std::optional<std::string> product_env(std::string_view key) {
    const std::string primary = "LAGOON_" + std::string(key);
    if (const auto value = env_var(primary.c_str())) {
        if (!trim_copy(*value).empty()) {
            return value;
        }
    }
    const std::string legacy = "CHAOS_" + std::string(key);
    if (const auto value = env_var(legacy.c_str())) {
        if (!trim_copy(*value).empty()) {
            return value;
        }
    }
    return std::nullopt;
}

std::filesystem::path config_dir_named(const std::filesystem::path& root) {
    const auto lagoon = root / "lagoon";
    const auto legacy = root / "chaos";
    std::error_code error;
    if (std::filesystem::exists(lagoon, error)) {
        return lagoon;
    }
    if (std::filesystem::exists(legacy, error)) {
        return legacy;
    }
    return lagoon;
}

std::filesystem::path chaos_home() {
    if (const auto configured = product_env("HOME")) {
        return path_from_utf8(trim_copy(*configured));
    }
    if (const auto config = env_var("XDG_CONFIG_HOME")) {
        const std::string trimmed = trim_copy(*config);
        if (!trimmed.empty()) {
            return config_dir_named(path_from_utf8(trimmed));
        }
    }
    if (const auto home = home_dir()) {
        return config_dir_named(*home / ".config");
    }
    return path_from_utf8(".config/lagoon");
}

std::filesystem::path expand_user_path(std::string_view raw) {
    const std::string text = trim_copy(raw);
    if (text == "~") {
        if (const auto home = home_dir()) {
            return *home;
        }
    }
    if (starts_with(text, "~/")) {
        if (const auto home = home_dir()) {
            return *home / path_from_utf8(std::string_view(text).substr(2));
        }
    }
    return path_from_utf8(text);
}

Result<std::string> read_text_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return Result<std::string>::failure("read " + path_to_utf8(path));
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

Result<std::vector<std::uint8_t>> read_binary_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return Result<std::vector<std::uint8_t>>::failure("read " + path_to_utf8(path));
    }
    in.seekg(0, std::ios::end);
    const auto size = in.tellg();
    if (size < 0) {
        return Result<std::vector<std::uint8_t>>::failure("read " + path_to_utf8(path));
    }
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (!data.empty()) {
        in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!in) {
            return Result<std::vector<std::uint8_t>>::failure("read " + path_to_utf8(path));
        }
    }
    return data;
}

Result<void> write_text_file(const std::filesystem::path& path, std::string_view text) {
    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return Result<void>::failure("write " + path_to_utf8(path));
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out) {
        return Result<void>::failure("write " + path_to_utf8(path));
    }
    return Result<void>::success();
}

Result<void> write_binary_file(const std::filesystem::path& path, std::span<const std::uint8_t> data) {
    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return Result<void>::failure("write " + path_to_utf8(path));
    }
    if (!data.empty()) {
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
    if (!out) {
        return Result<void>::failure("write " + path_to_utf8(path));
    }
    return Result<void>::success();
}

std::optional<std::string> env_var(const char* name) {
#ifdef _WIN32
    wchar_t wide_name[256];
    const int name_len = MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, 256);
    if (name_len <= 0) {
        return std::nullopt;
    }
    const DWORD needed = GetEnvironmentVariableW(wide_name, nullptr, 0);
    if (needed == 0) {
        return std::nullopt;
    }
    std::wstring wide(needed, L'\0');
    const DWORD wrote = GetEnvironmentVariableW(wide_name, wide.data(), needed);
    if (wrote == 0) {
        return std::nullopt;
    }
    wide.resize(wrote);
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) {
        return std::nullopt;
    }
    std::string out(static_cast<std::size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), bytes, nullptr, nullptr);
    return out;
#else
    const char* value = std::getenv(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    return std::string(value);
#endif
}

void set_env_var(const char* name, const char* value) {
#ifdef _WIN32
    wchar_t wide_name[256];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, 256);
    const int needed = MultiByteToWideChar(CP_UTF8, 0, value, -1, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(std::max(needed, 1)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value, -1, wide.data(), needed);
    SetEnvironmentVariableW(wide_name, wide.c_str());
#else
    setenv(name, value, 1);
#endif
}

void unset_env_var(const char* name) {
#ifdef _WIN32
    wchar_t wide_name[256];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, 256);
    SetEnvironmentVariableW(wide_name, nullptr);
#else
    unsetenv(name);
#endif
}

std::string join_strings(const std::vector<std::string>& parts, std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) {
            out.append(sep);
        }
        out.append(parts[i]);
    }
    return out;
}

std::uint64_t now_millis() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

std::string format_u64(std::uint64_t value) { return fmt::format("{}", value); }

std::string format_hex(std::uint64_t value) { return fmt::format("{:x}", value); }

std::string format_hex_pad(std::uint64_t value, int width) { return fmt::format("{:0{}x}", value, width); }

std::string format_dec_pad(std::uint64_t value, int width) { return fmt::format("{:0{}}", value, width); }

std::string format_f64(double value) { return fmt::format("{}", value); }

std::string format_pct(std::uint64_t numerator, std::uint64_t denominator) {
    const double pct = denominator == 0 ? 0.0 : (static_cast<double>(numerator) / static_cast<double>(denominator)) * 100.0;
    return fmt::format("{:.2f}", pct);
}

std::optional<std::uint64_t> parse_hex_token(std::string_view text) {
    const std::string trimmed = trim_copy(text);
    std::string_view hex = trimmed;
    if (starts_with(hex, "0x") || starts_with(hex, "0X")) {
        hex.remove_prefix(2);
    } else {
        return std::nullopt;
    }
    if (hex.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (char ch : hex) {
        const auto digit = static_cast<unsigned char>(ch);
        int nibble = -1;
        if (digit >= '0' && digit <= '9') {
            nibble = digit - '0';
        } else if (digit >= 'a' && digit <= 'f') {
            nibble = digit - 'a' + 10;
        } else if (digit >= 'A' && digit <= 'F') {
            nibble = digit - 'A' + 10;
        } else {
            return std::nullopt;
        }
        value = (value << 4U) | static_cast<std::uint64_t>(nibble);
    }
    return value;
}

std::optional<std::uint64_t> parse_u64_flexible(std::string_view text) {
    const std::string trimmed = trim_copy(text);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    if (starts_with(trimmed, "0x") || starts_with(trimmed, "0X")) {
        return parse_hex_token(trimmed);
    }
    bool all_hex = trimmed.size() >= 6;
    for (char ch : trimmed) {
        if (!std::isxdigit(static_cast<unsigned char>(ch))) {
            all_hex = false;
            break;
        }
    }
    try {
        if (all_hex && trimmed.find_first_not_of("0123456789") != std::string::npos) {
            return std::stoull(trimmed, nullptr, 16);
        }
        std::size_t used = 0;
        const auto value = std::stoull(trimmed, &used, 10);
        if (used != trimmed.size()) {
            return std::nullopt;
        }
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

CommandOutput run_command(const std::filesystem::path& program, const std::vector<std::string>& args,
                          const std::filesystem::path* cwd, bool quiet) {
    CommandOutput result;
#ifdef _WIN32
    std::wstring command = L"\"" + program.wstring() + L"\"";
    for (const auto& arg : args) {
        command += L" ";
        const auto wide = path_from_utf8(arg).wstring();
        command += L"\"" + wide + L"\"";
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    HANDLE out_read = nullptr;
    HANDLE out_write = nullptr;
    HANDLE err_read = nullptr;
    HANDLE err_write = nullptr;
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    if (!quiet) {
        CreatePipe(&out_read, &out_write, &security, 0);
        CreatePipe(&err_read, &err_write, &security, 0);
        SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(err_read, HANDLE_FLAG_INHERIT, 0);
        startup.hStdOutput = out_write;
        startup.hStdError = err_write;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    } else {
        startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }
    PROCESS_INFORMATION process{};
    std::wstring mutable_cmd = command;
    std::wstring directory = cwd != nullptr ? cwd->wstring() : L"";
    const BOOL ok = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                   cwd != nullptr ? directory.c_str() : nullptr, &startup, &process);
    if (out_write != nullptr) {
        CloseHandle(out_write);
    }
    if (err_write != nullptr) {
        CloseHandle(err_write);
    }
    if (!ok) {
        result.status = 1;
        result.err = "failed to start process";
        if (out_read != nullptr) {
            CloseHandle(out_read);
        }
        if (err_read != nullptr) {
            CloseHandle(err_read);
        }
        return result;
    }
    auto drain = [](HANDLE handle) {
        std::string text;
        if (handle == nullptr) {
            return text;
        }
        char buffer[4096];
        DWORD read = 0;
        while (ReadFile(handle, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
            text.append(buffer, buffer + read);
        }
        CloseHandle(handle);
        return text;
    };
    if (!quiet) {
        result.out = drain(out_read);
        result.err = drain(err_read);
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    result.status = static_cast<int>(code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return result;
#else
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    if (!quiet) {
        if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
            result.err = "pipe failed";
            return result;
        }
    }
    const pid_t pid = fork();
    if (pid < 0) {
        result.err = "fork failed";
        return result;
    }
    if (pid == 0) {
        if (cwd != nullptr) {
            if (chdir(cwd->c_str()) != 0) {
                _exit(127);
            }
        }
        if (!quiet) {
            dup2(out_pipe[1], STDOUT_FILENO);
            dup2(err_pipe[1], STDERR_FILENO);
            close(out_pipe[0]);
            close(out_pipe[1]);
            close(err_pipe[0]);
            close(err_pipe[1]);
        } else {
            const int devnull = open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
        }
        std::vector<char*> argv;
        const std::string program_text = program.string();
        argv.push_back(const_cast<char*>(program_text.c_str()));
        std::vector<std::string> storage = args;
        for (auto& arg : storage) {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    if (!quiet) {
        close(out_pipe[1]);
        close(err_pipe[1]);
        auto drain_fd = [](int fd) {
            std::string text;
            char buffer[4096];
            while (true) {
                const ssize_t n = read(fd, buffer, sizeof(buffer));
                if (n <= 0) {
                    break;
                }
                text.append(buffer, buffer + n);
            }
            close(fd);
            return text;
        };
        result.out = drain_fd(out_pipe[0]);
        result.err = drain_fd(err_pipe[0]);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        result.status = WEXITSTATUS(status);
    } else {
        result.status = 1;
    }
    return result;
#endif
}

std::optional<std::filesystem::path> which_cmd(std::string_view name) {
    const auto path_env = env_var("PATH");
    if (!path_env) {
        return std::nullopt;
    }
#ifdef _WIN32
    const char sep = ';';
    const std::string suffixes[] = {".exe", ".cmd", ".bat", ""};
#else
    const char sep = ':';
    const std::string suffixes[] = {""};
#endif
    std::size_t start = 0;
    const std::string& path = *path_env;
    while (start <= path.size()) {
        const auto pos = path.find(sep, start);
        const auto dir = path.substr(start, pos == std::string::npos ? std::string::npos : pos - start);
        if (!dir.empty()) {
            for (const auto& suffix : suffixes) {
                const auto candidate = path_from_utf8(dir) / (std::string(name) + suffix);
                std::error_code error;
                if (std::filesystem::is_regular_file(candidate, error)) {
                    return candidate;
                }
            }
        }
        if (pos == std::string::npos) {
            break;
        }
        start = pos + 1;
    }
    return std::nullopt;
}

}  // namespace chaos
