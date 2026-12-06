#pragma once

#include "chaos/result.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace chaos {

struct LangmodeFile {
    std::string rel_path;
    std::string symbol;
    bool operator==(const LangmodeFile& other) const { return rel_path == other.rel_path && symbol == other.symbol; }
};

[[nodiscard]] std::optional<std::string> symbol_from_src_path(std::string_view relative);
[[nodiscard]] Result<std::vector<LangmodeFile>> list_langmode_files(const std::filesystem::path& local_repo, std::string_view which);
[[nodiscard]] Result<std::vector<LangmodeFile>> list_phase1_layout_free(const std::filesystem::path& local_repo);
[[nodiscard]] Result<std::unordered_set<std::string>> phase1_symbol_set(const std::filesystem::path& local_repo);
[[nodiscard]] std::optional<std::string> read_src(const std::filesystem::path& local_repo, std::string_view relative);
[[nodiscard]] std::filesystem::path abs_src(const std::filesystem::path& local_repo, std::string_view relative);

}  // namespace chaos
