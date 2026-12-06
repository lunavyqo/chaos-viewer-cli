#include "chaos/modules.hpp"

#include <algorithm>
#include <unordered_map>

namespace chaos {
namespace {

const ModuleAgg* find_agg(const std::unordered_map<std::string, ModuleAgg>& stats, const std::string& name) {
    const auto found = stats.find(name);
    return found == stats.end() ? nullptr : &found->second;
}

}  // namespace

ModuleSort cycle_module_sort(ModuleSort mode) {
    switch (mode) {
    case ModuleSort::Name:
        return ModuleSort::OpenDesc;
    case ModuleSort::OpenDesc:
        return ModuleSort::OpenAsc;
    case ModuleSort::OpenAsc:
        return ModuleSort::Count;
    case ModuleSort::Count:
        return ModuleSort::Bytes;
    case ModuleSort::Bytes:
        return ModuleSort::Name;
    }
    return ModuleSort::Name;
}

const char* module_sort_label(ModuleSort mode) {
    switch (mode) {
    case ModuleSort::Name:
        return "name (a–z)";
    case ModuleSort::OpenDesc:
        return "worst first (most unmatched left)";
    case ModuleSort::OpenAsc:
        return "best first (fewest unmatched left)";
    case ModuleSort::Count:
        return "most functions";
    case ModuleSort::Bytes:
        return "most bytes";
    }
    return "name (a–z)";
}

const char* module_sort_short(ModuleSort mode) {
    switch (mode) {
    case ModuleSort::Name:
        return "name";
    case ModuleSort::OpenDesc:
        return "worst";
    case ModuleSort::OpenAsc:
        return "best";
    case ModuleSort::Count:
        return "count";
    case ModuleSort::Bytes:
        return "bytes";
    }
    return "name";
}

void sort_modules(std::vector<std::string>& modules, const std::vector<std::pair<std::string, ModuleAgg>>& rows, ModuleSort mode) {
    std::unordered_map<std::string, ModuleAgg> stats;
    for (const auto& row : rows) {
        stats.emplace(row.first, row.second);
    }
    std::sort(modules.begin(), modules.end(), [&stats, mode](const std::string& lhs, const std::string& rhs) {
        const auto* left = find_agg(stats, lhs);
        const auto* right = find_agg(stats, rhs);
        const auto open_of = [](const ModuleAgg* agg) { return agg == nullptr ? std::size_t{0} : agg->open(); };
        const auto total_of = [](const ModuleAgg* agg) { return agg == nullptr ? std::size_t{0} : agg->total; };
        const auto bytes_of = [](const ModuleAgg* agg) { return agg == nullptr ? std::uint64_t{0} : agg->bytes; };
        if (mode == ModuleSort::Name) {
            return lhs < rhs;
        }
        if (mode == ModuleSort::OpenDesc) {
            if (open_of(left) != open_of(right)) {
                return open_of(left) > open_of(right);
            }
            return lhs < rhs;
        }
        if (mode == ModuleSort::OpenAsc) {
            if (open_of(left) != open_of(right)) {
                return open_of(left) < open_of(right);
            }
            return lhs < rhs;
        }
        if (mode == ModuleSort::Count) {
            if (total_of(left) != total_of(right)) {
                return total_of(left) > total_of(right);
            }
            return lhs < rhs;
        }
        if (bytes_of(left) != bytes_of(right)) {
            return bytes_of(left) > bytes_of(right);
        }
        return lhs < rhs;
    });
}

}  // namespace chaos
