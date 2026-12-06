#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace chaos {

struct AttemptRecord {
    std::optional<std::uint32_t> schema_version;
    std::optional<std::string> function_id;
    std::optional<std::string> attempt_id;
    std::optional<std::string> parent_attempt_id;
    std::optional<std::string> module;
    std::optional<std::string> name;
    std::optional<std::string> status;
    std::optional<std::string> kind;
    std::optional<std::string> model;
    std::optional<std::string> reasoning;
    std::optional<std::string> harness;
    std::optional<std::string> author;
    std::optional<std::uint64_t> divergences;
    std::optional<std::uint64_t> prev_best_divergences;
    std::optional<bool> improved_near_miss;
    std::optional<std::string> note;
    std::optional<bool> used_near_miss_draft;
    std::optional<bool> used_ghidra_draft;

    [[nodiscard]] std::optional<std::string> function_id_trimmed() const;
    [[nodiscard]] std::optional<std::string> attempt_id_trimmed() const;
    [[nodiscard]] static std::string short_id(std::string_view id);
    [[nodiscard]] std::string summary_line() const;
};

struct AttemptLog {
    std::unordered_map<std::string, std::vector<AttemptRecord>> by_function;
    std::optional<std::filesystem::path> path;

    [[nodiscard]] bool empty() const { return by_function.empty(); }
    [[nodiscard]] std::size_t function_count() const { return by_function.size(); }
    [[nodiscard]] const std::vector<AttemptRecord>& attempts_for(std::string_view function_id) const;
    [[nodiscard]] static AttemptLog load_from_local_repo(const std::filesystem::path* local_repo);
    [[nodiscard]] static AttemptLog load_path(const std::filesystem::path& path);
    [[nodiscard]] std::vector<std::string> format_tree_lines(std::string_view function_id, std::size_t max_nodes) const;
};

[[nodiscard]] bool lock_is_mine(std::string_view lock_handle, const std::string* my_handle);

}  // namespace chaos
