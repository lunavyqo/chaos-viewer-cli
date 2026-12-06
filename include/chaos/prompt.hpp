#pragma once

#include "chaos/claims.hpp"
#include "chaos/result.hpp"
#include "chaos/schema.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace chaos {

inline constexpr std::size_t batch_max = 16;

enum class CppMigratePhase { Phase1SdkNamespaces, General };

[[nodiscard]] const char* cpp_migrate_phase_label(CppMigratePhase phase);
[[nodiscard]] const char* cpp_migrate_phase_str(CppMigratePhase phase);
[[nodiscard]] std::optional<CppMigratePhase> parse_cpp_migrate_phase(std::string_view text);

struct NearMissDraft {
    std::string text;
    std::optional<std::uint64_t> draft_div;
    std::string source;
};

struct PromptOptions {
    std::optional<ClaimsSession> claims_session;
    bool include_near_miss_draft = true;
    bool include_ghidra_draft = true;
    std::optional<std::filesystem::path> ghidra_dir;
    std::optional<std::filesystem::path> hexrays_dir;
    std::optional<std::filesystem::path> local_repo;
    std::optional<std::string> provenance_model;
    std::optional<std::string> provenance_reasoning;
    std::optional<std::string> provenance_harness;
    std::optional<std::string> quick_addition;
    std::optional<CppMigratePhase> cpp_migrate_phase;
};

struct FunctionPrompt {
    ChaosFunction function;
    std::optional<FunctionDetail> detail;
};

[[nodiscard]] std::string append_quick_addition(std::string body, const PromptOptions& options);
[[nodiscard]] bool is_ghidra_scaffold_text(std::string_view text);
[[nodiscard]] bool is_hexrays_scaffold_text(std::string_view text);
[[nodiscard]] std::optional<std::string> load_decomp_dump_file(const std::filesystem::path& dir, std::uint64_t addr);
[[nodiscard]] std::optional<std::string> resolve_ghidra_draft(const ChaosFunction& function, const FunctionDetail* detail, const PromptOptions& options);
[[nodiscard]] std::optional<std::string> resolve_hexrays_draft(const ChaosFunction& function, const PromptOptions& options);
[[nodiscard]] std::optional<std::uint32_t> overlay_index(std::string_view module);
[[nodiscard]] std::vector<std::string> ida_bin_candidates(std::string_view module);
[[nodiscard]] std::optional<std::uint32_t> module_image_base(const std::filesystem::path& repo, std::string_view module);
[[nodiscard]] std::optional<std::uint32_t> parse_overlay_base(std::string_view yaml, std::uint32_t want);
[[nodiscard]] Result<void> write_arm_le_elf(std::span<const std::uint8_t> payload, std::uint32_t base, const std::filesystem::path& dest);
[[nodiscard]] std::optional<std::filesystem::path> ensure_overlay_elf(const std::filesystem::path& repo, std::string_view module, std::uint32_t index,
                                                                      std::uint32_t base);
[[nodiscard]] std::optional<std::filesystem::path> resolve_ida_bin(const std::filesystem::path& repo, std::string_view module);
[[nodiscard]] std::optional<NearMissDraft> load_nearmiss_db_tip(const std::filesystem::path& repo, std::string_view module, std::uint64_t addr);
[[nodiscard]] std::optional<NearMissDraft> resolve_near_miss_draft(const ChaosFunction& function, const FunctionDetail* detail,
                                                                   const PromptOptions& options);
[[nodiscard]] std::string build_prompt(const ProjectConfig& project, const std::vector<FunctionPrompt>& functions, const PromptOptions& options);
[[nodiscard]] std::string build_builtin_prompt(const ProjectConfig& project, const std::vector<FunctionPrompt>& functions, const PromptOptions& options);
[[nodiscard]] std::string build_experimental_prompt(const ProjectConfig& project, const std::vector<FunctionPrompt>& functions,
                                                    const PromptOptions& options);
[[nodiscard]] std::vector<std::string> claims_and_cleanup_block(const ProjectConfig& project, std::size_t count, const ClaimsSession* session);
[[nodiscard]] std::string operator_github_handle(const PromptOptions& options);

}  // namespace chaos
