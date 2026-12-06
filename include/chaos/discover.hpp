#pragma once

#include "chaos/http.hpp"
#include "chaos/result.hpp"
#include "chaos/schema.hpp"

#include <optional>
#include <string>
#include <utility>

namespace chaos {

[[nodiscard]] std::optional<std::pair<std::string, std::string>> parse_github(std::string_view github);
[[nodiscard]] bool sources_equivalent(std::string_view lhs, std::string_view rhs);
[[nodiscard]] Result<ChaosDb> try_load_atlas(const HttpClient& client, std::string_view url);
[[nodiscard]] Result<std::pair<std::string, ChaosDb>> discover_lagoon_db(const HttpClient& client, std::string_view github,
                                                                        const std::string* branch);
[[nodiscard]] Result<std::string> discover_data_url(const HttpClient& client, std::string_view github, const std::string* branch);

}  // namespace chaos
