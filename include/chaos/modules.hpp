#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace chaos {

enum class ModuleSort { Name, OpenDesc, OpenAsc, Count, Bytes };

struct ModuleAgg {
    std::size_t matched = 0;
    std::size_t total = 0;
    std::uint64_t bytes = 0;
    [[nodiscard]] std::size_t open() const { return total > matched ? total - matched : 0; }
};

[[nodiscard]] ModuleSort cycle_module_sort(ModuleSort mode);
[[nodiscard]] const char* module_sort_label(ModuleSort mode);
[[nodiscard]] const char* module_sort_short(ModuleSort mode);
void sort_modules(std::vector<std::string>& modules, const std::vector<std::pair<std::string, ModuleAgg>>& stats, ModuleSort mode);

}  // namespace chaos
