#pragma once

#include "chaos/schema.hpp"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace chaos {

enum class PriorityMode { Nearly, Scaffolded, Biggest, Smallest };

[[nodiscard]] const char* priority_mode_str(PriorityMode mode);
[[nodiscard]] std::optional<PriorityMode> parse_priority_mode(std::string_view text);
[[nodiscard]] const char* priority_mode_label(PriorityMode mode);
[[nodiscard]] PriorityMode cycle_priority_mode(PriorityMode mode);

[[nodiscard]] std::vector<const ChaosFunction*> priority_rows(const std::vector<ChaosFunction>& functions,
                                                              const std::unordered_map<std::string, std::string>& locked_by, PriorityMode mode);

}  // namespace chaos
