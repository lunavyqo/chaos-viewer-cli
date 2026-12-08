#pragma once

#include "chaos/result.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace chaos {

struct GenerateOptions {
    std::filesystem::path asm_dir;
    std::string name;
    std::string github;
    std::optional<std::string> read_first;
    std::optional<std::string> rules;
    std::optional<std::string> verify_command;
    std::string generated_at;
};

struct GeneratedAtlas {
    std::string json;
    std::uint64_t functions = 0;
    std::uint64_t function_bytes = 0;
    std::uint64_t data = 0;
    std::uint64_t data_bytes = 0;
    std::uint64_t modules = 0;
};

[[nodiscard]] std::filesystem::path default_atlas_path(const std::filesystem::path& asm_dir);
[[nodiscard]] Result<GeneratedAtlas> generate_lagoon_db(const GenerateOptions& options);

}  // namespace chaos
