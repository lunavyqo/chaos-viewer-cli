#pragma once

#include "chaos/conventions.hpp"
#include "chaos/result.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace chaos {

struct ProjectProfile {
    std::string id;
    std::string name;
    std::string source;
    std::optional<std::string> branch;
    Convention convention = Convention::Default;
    std::optional<std::string> local_repo;
    std::optional<std::string> atlas_url;
};

struct ProjectStore {
    std::filesystem::path path;
    std::vector<ProjectProfile> projects;
    std::filesystem::path config_path;
    std::optional<std::string> active_id;
    std::string load_error;

    [[nodiscard]] static ProjectStore load();
    [[nodiscard]] static ProjectStore load_from_home(const std::filesystem::path& home);
    void reload();
    [[nodiscard]] const ProjectProfile* get(std::string_view id) const;
    [[nodiscard]] std::optional<std::size_t> index_of(std::string_view id) const;
    [[nodiscard]] Result<void> save() const;
    [[nodiscard]] Result<void> set_active(const std::string* id);
    [[nodiscard]] Result<void> upsert(ProjectProfile profile);
    [[nodiscard]] Result<bool> remove(std::string_view id);
    [[nodiscard]] static std::string suggest_id(std::string_view source);
};

[[nodiscard]] Result<std::string> sanitize_project_id(std::string_view raw);

}  // namespace chaos
