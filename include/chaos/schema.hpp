#pragma once

#include "chaos/result.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace chaos {

enum class ProvenanceKind { Human, Ai };

struct MatchProvenance {
    ProvenanceKind kind = ProvenanceKind::Human;
    std::string model;
    std::optional<std::string> reasoning;
    std::optional<std::string> harness;
    std::optional<std::string> by;
    std::optional<std::string> note;

    [[nodiscard]] std::string summary() const;
    [[nodiscard]] bool is_complete() const;
    [[nodiscard]] bool operator==(const MatchProvenance& other) const;
};

struct ProjectConfig {
    std::string name;
    std::optional<std::string> title;
    std::optional<std::string> tagline;
    std::string github;
    std::optional<std::string> compiler;
    std::optional<std::string> cpp_note;
    std::optional<std::string> setup;
    std::optional<std::string> verify_command;
    std::optional<std::string> read_first;
    std::optional<std::string> rules;
    std::optional<std::string> near_miss_note;
    std::optional<std::string> data_url;
    std::optional<std::string> claims_api;
    std::optional<std::string> claims_auth_url;
    std::optional<std::string> discord;

    static constexpr const char* local_config_rel_paths[] = {"tools/lagoon.config.json", "lagoon.config.json"};

    [[nodiscard]] static std::optional<ProjectConfig> load_from_local_repo(const std::filesystem::path& local_repo);
    void overlay_nonempty(const ProjectConfig& other);
    [[nodiscard]] static ProjectConfig resolve_for_prompt(const ProjectConfig& atlas,
                                                          const std::filesystem::path* local_repo);
};

struct Stats {
    std::uint64_t total_functions = 0;
    std::uint64_t matched_functions = 0;
    std::uint64_t total_bytes = 0;
    std::uint64_t matched_bytes = 0;
    std::uint64_t module_count = 0;
};

struct ChaosFunction {
    std::string id;
    std::string module;
    std::string name;
    std::uint64_t addr = 0;
    std::uint64_t size = 0;
    bool matched = false;
    std::optional<std::string> src_path;
    std::optional<std::string> author;
    std::optional<std::uint64_t> div;
    std::optional<std::string> cat;
    std::optional<std::string> floor;
    std::optional<double> sim;
    std::optional<std::string> sibling;
    std::optional<MatchProvenance> match_provenance;
};

struct FunctionDetail {
    std::optional<std::vector<std::string>> callees;
    std::optional<std::vector<std::string>> called_by;
    std::optional<std::vector<std::string>> disasm;
    std::optional<std::vector<std::string>> pool;
    std::optional<std::string> draft;
    std::optional<std::uint64_t> draft_div;
};

struct ChaosDb {
    std::string generated_at;
    std::optional<ProjectConfig> project;
    Stats stats;
    std::vector<ChaosFunction> functions;
    std::vector<ChaosFunction> data;

    [[nodiscard]] double match_pct_functions() const;
    [[nodiscard]] double match_pct_bytes() const;
    [[nodiscard]] std::string project_name() const;
    [[nodiscard]] const ChaosFunction* find_by_id(std::string_view id) const;
    [[nodiscard]] const ChaosFunction* find_by_name(std::string_view name) const;
};

[[nodiscard]] Result<ChaosDb> parse_lagoon_db_json(std::string_view text);
[[nodiscard]] Result<ProjectConfig> parse_project_config_json(std::string_view text);
[[nodiscard]] Result<FunctionDetail> parse_function_detail_json(std::string_view text);
[[nodiscard]] std::string match_provenance_to_json(const MatchProvenance& value);
[[nodiscard]] Result<MatchProvenance> match_provenance_from_json(std::string_view text);

[[nodiscard]] std::string fill_template(std::string_view text, const ProjectConfig& project, const ChaosFunction& fn);

}  // namespace chaos
