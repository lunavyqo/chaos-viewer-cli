#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace chaos {

enum class ToolCategory { Core, Atlas, Experimental, Automation, Coordination, Optional };

[[nodiscard]] const char* tool_category_label(ToolCategory category);
[[nodiscard]] ToolCategory cycle_tool_category(ToolCategory category);

struct ToolCard {
    const char* name;
    ToolCategory category;
    const char* summary;
    const char* changes;
    const char* detect0;
    const char* detect1;
};

[[nodiscard]] const std::vector<ToolCard>& tool_cards();
[[nodiscard]] bool tool_present(const std::filesystem::path& repo, const ToolCard& card);
[[nodiscard]] std::optional<std::filesystem::path> tool_found_path(const std::filesystem::path& repo, const ToolCard& card);
[[nodiscard]] std::vector<std::size_t> filtered_tool_indices(const ToolCategory* category);

}  // namespace chaos
