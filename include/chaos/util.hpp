#pragma once

#include "chaos/result.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace chaos {

[[nodiscard]] std::string trim_copy(std::string_view text);
[[nodiscard]] std::string trim_end_copy(std::string_view text);
[[nodiscard]] bool iequals(std::string_view lhs, std::string_view rhs);
[[nodiscard]] std::string ascii_lower(std::string_view text);
[[nodiscard]] bool contains_ignore_ascii_case(std::string_view haystack, std::string_view needle_lower);
[[nodiscard]] bool starts_with(std::string_view text, std::string_view prefix);
[[nodiscard]] bool ends_with(std::string_view text, std::string_view suffix);

[[nodiscard]] std::filesystem::path path_from_utf8(std::string_view text);
[[nodiscard]] std::string path_to_utf8(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path expand_user_path(std::string_view raw);
[[nodiscard]] std::optional<std::filesystem::path> home_dir();
[[nodiscard]] std::filesystem::path chaos_home();

[[nodiscard]] Result<std::string> read_text_file(const std::filesystem::path& path);
[[nodiscard]] Result<std::vector<std::uint8_t>> read_binary_file(const std::filesystem::path& path);
[[nodiscard]] Result<void> write_text_file(const std::filesystem::path& path, std::string_view text);
[[nodiscard]] Result<void> write_binary_file(const std::filesystem::path& path, std::span<const std::uint8_t> data);

[[nodiscard]] std::optional<std::string> env_var(const char* name);
// LAGOON_<key>, then the older CHAOS_<key> if the new one is unset.
[[nodiscard]] std::optional<std::string> product_env(std::string_view key);
void set_env_var(const char* name, const char* value);
void unset_env_var(const char* name);

[[nodiscard]] std::string join_strings(const std::vector<std::string>& parts, std::string_view sep);
[[nodiscard]] std::uint64_t now_millis();
[[nodiscard]] std::string format_u64(std::uint64_t value);
[[nodiscard]] std::string format_hex(std::uint64_t value);
[[nodiscard]] std::string format_hex_pad(std::uint64_t value, int width);
[[nodiscard]] std::string format_dec_pad(std::uint64_t value, int width);
[[nodiscard]] std::string format_f64(double value);
[[nodiscard]] std::string format_pct(std::uint64_t numerator, std::uint64_t denominator);

[[nodiscard]] std::optional<std::uint64_t> parse_u64_flexible(std::string_view text);
[[nodiscard]] std::optional<std::uint64_t> parse_hex_token(std::string_view text);

struct CommandOutput {
    int status = 1;
    std::string out;
    std::string err;
    [[nodiscard]] bool ok() const noexcept { return status == 0; }
};

[[nodiscard]] CommandOutput run_command(const std::filesystem::path& program, const std::vector<std::string>& args,
                                        const std::filesystem::path* cwd, bool quiet);

[[nodiscard]] std::optional<std::filesystem::path> which_cmd(std::string_view name);

}  // namespace chaos
