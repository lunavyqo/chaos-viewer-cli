#pragma once

#include "chaos/schema.hpp"

#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace chaos {

enum class PriorityMode { Nearly, Scaffolded, Biggest, Smallest };

[[nodiscard]] const char* priority_mode_str(PriorityMode mode);
[[nodiscard]] std::optional<PriorityMode> parse_priority_mode(std::string_view text);
[[nodiscard]] const char* priority_mode_label(PriorityMode mode);
[[nodiscard]] PriorityMode cycle_priority_mode(PriorityMode mode);

enum class CppMigrateSort { Name, SizeAsc, SizeDesc };

[[nodiscard]] CppMigrateSort cycle_cpp_migrate_sort(CppMigrateSort sort);
[[nodiscard]] const char* cpp_migrate_sort_label(CppMigrateSort sort);

[[nodiscard]] std::vector<const ChaosFunction*> priority_rows(const std::vector<ChaosFunction>& functions,
                                                              const std::unordered_map<std::string, std::string>& locked_by, PriorityMode mode);
[[nodiscard]] bool is_layout_free_fn(const ChaosFunction& function, const std::unordered_set<std::string>& symbols);
[[nodiscard]] std::vector<const ChaosFunction*> cpp_migrate_rows(const std::vector<ChaosFunction>& functions,
                                                                 const std::unordered_map<std::string, std::string>& locked_by,
                                                                 const std::unordered_set<std::string>& symbols, CppMigrateSort sort);
[[nodiscard]] std::vector<const ChaosFunction*> priority_rows_cpp_phase1(const std::vector<ChaosFunction>& functions,
                                                                         const std::unordered_map<std::string, std::string>& locked_by,
                                                                         const std::unordered_set<std::string>& symbols);

}  // namespace chaos
