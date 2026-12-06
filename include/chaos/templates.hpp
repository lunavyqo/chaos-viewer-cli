#pragma once

#include "chaos/prompt.hpp"
#include "chaos/result.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace chaos {

inline constexpr const char* builtin_template_id = "lagoon";
inline constexpr const char* builtin_template_name = "Lagoon (match + provenance)";
inline constexpr const char* builtin_experimental_id = "lagoon-experimental";
inline constexpr const char* builtin_experimental_name = "Lagoon (alias · was experimental)";

struct ProvenanceModel {
    const char* slug;
    const char* label;
};

inline constexpr ProvenanceModel provenance_models[] = {
    {"grok-4.5", "Grok 4.5"},
    {"grok-4.6", "Grok 4.6"},
    {"composer-2.5", "Composer 2.5"},
    {"claude-sonnet-5", "Claude Sonnet 5"},
    {"claude-opus-4.8", "Claude Opus 4.8"},
    {"claude-opus-4.7", "Claude Opus 4.7"},
    {"claude-opus-4.6", "Claude Opus 4.6"},
    {"claude-fable-5", "Claude Fable 5"},
    {"gpt-5.6-luna", "GPT 5.6 Luna"},
    {"gpt-5.6-terra", "GPT 5.6 Terra"},
    {"gpt-5.6-sol", "GPT 5.6 Sol"},
    {"deepseek-v4-flash", "DeepSeek V4 Flash"},
    {"deepseek-v4-pro", "DeepSeek V4 Pro"},
    {"glm-5.2", "GLM 5.2"},
    {"kimi-k3", "Kimi K3"},
    {"kimi-3", "Kimi 3"},
    {"hy3", "Hy3"},
    {"stepfun-3.7", "StepFun 3.7"},
    {"muse-spark-1.1", "Muse Spark 1.1"},
    {"gemini-3.5-pro", "Gemini 3.5 Pro"},
    {"gemini-3.5-flash", "Gemini 3.5 Flash"},
};

inline constexpr std::size_t provenance_model_count = sizeof(provenance_models) / sizeof(provenance_models[0]);
inline constexpr std::string_view provenance_reasoning_levels[] = {"max", "xhigh", "high", "medium", "low", "none"};
inline constexpr std::string_view provenance_harness_presets[] = {"grok-build", "cursor-agent", "claude-code", "codex",
                                                                  "opencode",   "antigravity",  "manual"};

struct UserConfig {
    std::string default_template = builtin_template_id;
    std::optional<std::string> active_project;
    std::optional<std::string> default_agent;
    std::optional<std::string> grok_bin;
    std::optional<std::string> codex_bin;
    std::optional<std::string> claude_bin;
    std::optional<std::string> antigravity_bin;
    std::optional<std::string> cursor_bin;
    std::optional<std::string> grok_mode;
    std::vector<std::string> grok_extra_args;
    std::vector<std::string> codex_extra_args;
    std::vector<std::string> claude_extra_args;
    std::vector<std::string> antigravity_extra_args;
    std::vector<std::string> cursor_extra_args;
    std::optional<std::string> opencode_bin;
    std::vector<std::string> opencode_extra_args;
    std::optional<std::string> grok_default_repo;
    bool agent_isolate_worktrees = true;
    std::optional<std::string> grok_terminal;
    std::optional<std::string> provenance_model;
    std::string provenance_reasoning = "high";
    std::string provenance_harness = "grok-build";
};

struct UserTemplateFile {
    std::string name;
    std::string description;
    std::string header;
    std::string function;
    std::string footer;
};

struct TemplateEntry {
    std::string id;
    std::string name;
    std::string description;
    bool builtin = false;
    std::optional<UserTemplateFile> user;
    std::optional<std::filesystem::path> path;
};

struct TemplateStore {
    UserConfig config;
    std::filesystem::path config_path;
    std::filesystem::path templates_dir;
    std::vector<TemplateEntry> entries;

    [[nodiscard]] static TemplateStore load();
    [[nodiscard]] std::string default_id() const;
    [[nodiscard]] const TemplateEntry* get(std::string_view id) const;
    [[nodiscard]] std::optional<std::size_t> index_of(std::string_view id) const;
    [[nodiscard]] std::string cycle_id(std::string_view current, int delta) const;
    [[nodiscard]] Result<void> set_default(std::string_view id);
    [[nodiscard]] Result<void> set_default_agent(std::string_view agent_id);
    [[nodiscard]] std::string provenance_model() const;
    [[nodiscard]] std::string provenance_model_label() const;
    [[nodiscard]] std::string provenance_reasoning() const;
    [[nodiscard]] std::string provenance_harness() const;
    [[nodiscard]] Result<std::string> set_provenance_model(std::string_view slug);
    [[nodiscard]] Result<std::string> cycle_provenance_reasoning(int delta);
    [[nodiscard]] Result<std::string> cycle_provenance_harness(int delta);
    void reload();
    [[nodiscard]] const std::filesystem::path* path_for(std::string_view id) const;
    [[nodiscard]] Result<std::filesystem::path> editable_path(std::string_view id) const;
    [[nodiscard]] Result<std::filesystem::path> create_from_builtin(std::string_view id, const std::string* display_name) const;
    [[nodiscard]] Result<std::string> render(std::string_view id, const ProjectConfig& project, const std::vector<FunctionPrompt>& functions,
                                             const PromptOptions& options) const;
};

[[nodiscard]] std::string_view canonical_template_id(std::string_view id);
[[nodiscard]] bool is_builtin_template_id(std::string_view id);
[[nodiscard]] std::optional<std::size_t> provenance_model_index(std::string_view slug);
[[nodiscard]] std::string provenance_model_label_for(std::string_view slug);
[[nodiscard]] UserConfig load_user_config(const std::filesystem::path& path);
[[nodiscard]] Result<void> save_user_config(const std::filesystem::path& path, const UserConfig& config);
[[nodiscard]] std::string preferred_editor();
[[nodiscard]] Result<void> open_in_editor(const std::filesystem::path& path);
[[nodiscard]] Result<std::string> sanitize_template_id(std::string_view raw);
[[nodiscard]] std::string chaos_viewer_scaffold_toml(std::string_view display_name);
[[nodiscard]] std::string render_user_template(const UserTemplateFile& file, const ProjectConfig& project,
                                               const std::vector<FunctionPrompt>& functions, const PromptOptions& options);

}  // namespace chaos
