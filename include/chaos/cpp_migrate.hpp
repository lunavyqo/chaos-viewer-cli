#pragma once

#include "chaos/prompt.hpp"

namespace chaos {

inline constexpr const char* cpp_migrate_id = "lagoon-cpp-migrate";
inline constexpr const char* cpp_migrate_name = "C++ migrate (runbook · readable · byte-match)";

[[nodiscard]] std::string build_cpp_migrate_prompt(const ProjectConfig& project, const std::vector<FunctionPrompt>& functions,
                                                   const PromptOptions& options);

}  // namespace chaos
