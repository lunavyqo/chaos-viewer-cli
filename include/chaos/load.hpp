#pragma once

#include "chaos/discover.hpp"
#include "chaos/http.hpp"
#include "chaos/result.hpp"
#include "chaos/schema.hpp"

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace chaos {

inline constexpr std::size_t detail_prewarm_concurrency = 2;

enum class DataSourceKind { Path, Url };

struct DataSource {
    DataSourceKind kind = DataSourceKind::Path;
    std::string text;

    [[nodiscard]] static DataSource from_input(std::string_view input);
    [[nodiscard]] std::string display() const;
};

[[nodiscard]] std::string details_base_from_source(const DataSource& source);

struct LoadRequest {
    const std::string* input = nullptr;
    const std::string* repo = nullptr;
    const std::string* branch = nullptr;
    const std::string* preferred_atlas_url = nullptr;
    bool fresh = false;
};

[[nodiscard]] Result<std::pair<ChaosDb, DataSource>> load_lagoon_db(const HttpClient& client, const LoadRequest& request);

inline constexpr const char* missing_atlas_message =
    "no lagoon-db.json next to lagoon (looked beside the executable and the current directory for data/lagoon-db.json, lagoon-db.json, and docs/lagoon-db.json)";

// data/lagoon-db.json, then lagoon-db.json, then docs/lagoon-db.json under root.
[[nodiscard]] std::optional<std::filesystem::path> find_local_atlas(const std::filesystem::path& root);

// Same search, starting at this directory and walking up toward the filesystem root.
[[nodiscard]] std::optional<std::filesystem::path> find_local_atlas_above(const std::filesystem::path& start);

// The atlas beside this binary (tools/bin/lagoon lives in the checkout), then beside the current directory.
[[nodiscard]] std::optional<std::filesystem::path> find_project_atlas();

// The checkout that owns an atlas file. data/ and docs/ sit one level down.
[[nodiscard]] std::filesystem::path checkout_for_atlas(const std::filesystem::path& atlas);

class DetailCache {
public:
    explicit DetailCache(std::string base);

    [[nodiscard]] const std::string& base() const { return base_; }
    [[nodiscard]] bool is_module_loaded(std::string_view module) const;
    [[nodiscard]] std::size_t loaded_module_count() const;
    [[nodiscard]] std::vector<std::string> loaded_modules() const;
    [[nodiscard]] std::optional<std::optional<FunctionDetail>> get_if_module_loaded(std::string_view module, std::string_view name) const;

    Result<void> ensure_module(const HttpClient& client, std::string_view module);
    [[nodiscard]] Result<std::optional<FunctionDetail>> load_function(const HttpClient& client, std::string_view module,
                                                                      std::string_view name);

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::unordered_map<std::string, FunctionDetail>> modules_;
    std::string base_;
};

[[nodiscard]] Result<std::unordered_map<std::string, FunctionDetail>> parse_detail_chunk(std::string_view text);

}  // namespace chaos
