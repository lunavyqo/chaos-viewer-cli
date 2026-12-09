#include "chaos/load.hpp"

#include "chaos/util.hpp"

#include <nlohmann/json.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace chaos {
namespace {

std::string cache_bust(std::string_view url) {
    const auto stamp = now_millis();
    if (url.find('?') != std::string_view::npos) {
        return std::string(url) + "&t=" + format_u64(stamp);
    }
    return std::string(url) + "?t=" + format_u64(stamp);
}

Result<std::string> fetch_text(const HttpClient& client, std::string_view url, bool fresh) {
    const std::string request = fresh ? cache_bust(url) : std::string(url);
    auto response = client.get(request);
    if (!response.ok()) {
        return Result<std::string>::failure(response.message());
    }
    if (!response.value().ok()) {
        return Result<std::string>::failure("HTTP error for " + std::string(url));
    }
    return response.value().body;
}

}  // namespace

DataSource DataSource::from_input(std::string_view input) {
    DataSource source;
    if (starts_with(input, "http://") || starts_with(input, "https://")) {
        source.kind = DataSourceKind::Url;
    } else {
        source.kind = DataSourceKind::Path;
    }
    source.text = std::string(input);
    return source;
}

std::string DataSource::display() const { return text; }

std::string details_base_from_source(const DataSource& source) {
    if (source.kind == DataSourceKind::Path) {
        const auto path = path_from_utf8(source.text);
        const auto parent = path.has_parent_path() ? path.parent_path() : path_from_utf8(".");
        std::string base = path_to_utf8(parent / "details");
        if (base.empty() || (base.back() != '/' && base.back() != '\\')) {
#ifdef _WIN32
            base.push_back('\\');
#else
            base.push_back('/');
#endif
        }
        return base;
    }
    const auto slash = source.text.rfind('/');
    if (slash == std::string::npos) {
        return source.text + "/details/";
    }
    return source.text.substr(0, slash + 1) + "details/";
}

Result<std::pair<ChaosDb, DataSource>> load_lagoon_db(const HttpClient& client, const LoadRequest& request) {
    if (request.preferred_atlas_url != nullptr) {
        const std::string url = trim_copy(*request.preferred_atlas_url);
        if (!url.empty()) {
            auto body = fetch_text(client, url, request.fresh);
            if (body.ok()) {
                auto db = parse_lagoon_db_json(body.value());
                if (db.ok()) {
                    DataSource source;
                    source.kind = DataSourceKind::Url;
                    source.text = url;
                    return std::make_pair(std::move(db.value()), std::move(source));
                }
            }
        }
    }
    if (request.repo != nullptr) {
        auto discovered = discover_lagoon_db(client, *request.repo, request.branch);
        if (!discovered.ok()) {
            return Result<std::pair<ChaosDb, DataSource>>::failure(discovered.message());
        }
        DataSource source;
        source.kind = DataSourceKind::Url;
        source.text = discovered.value().first;
        return std::make_pair(std::move(discovered.value().second), std::move(source));
    }
    if (request.input == nullptr) {
        return Result<std::pair<ChaosDb, DataSource>>::failure(missing_atlas_message);
    }
    const std::string& input = *request.input;
    if (input.find("github.com/") != std::string::npos && input.find("raw.githubusercontent.com") == std::string::npos &&
        !ends_with(input, ".json")) {
        auto discovered = discover_lagoon_db(client, input, request.branch);
        if (!discovered.ok()) {
            return Result<std::pair<ChaosDb, DataSource>>::failure(discovered.message());
        }
        DataSource source;
        source.kind = DataSourceKind::Url;
        source.text = discovered.value().first;
        return std::make_pair(std::move(discovered.value().second), std::move(source));
    }
    DataSource source = DataSource::from_input(input);
    if (source.kind == DataSourceKind::Path) {
        auto text = read_text_file(path_from_utf8(source.text));
        if (!text.ok()) {
            return Result<std::pair<ChaosDb, DataSource>>::failure(text.message());
        }
        auto db = parse_lagoon_db_json(text.value());
        if (!db.ok()) {
            return Result<std::pair<ChaosDb, DataSource>>::failure(db.message());
        }
        return std::make_pair(std::move(db.value()), std::move(source));
    }
    if (request.fresh) {
        auto body = fetch_text(client, source.text, true);
        if (!body.ok()) {
            return Result<std::pair<ChaosDb, DataSource>>::failure(body.message());
        }
        auto db = parse_lagoon_db_json(body.value());
        if (!db.ok()) {
            return Result<std::pair<ChaosDb, DataSource>>::failure(db.message());
        }
        return std::make_pair(std::move(db.value()), std::move(source));
    }
    auto db = try_load_atlas(client, source.text);
    if (!db.ok()) {
        return Result<std::pair<ChaosDb, DataSource>>::failure(db.message());
    }
    return std::make_pair(std::move(db.value()), std::move(source));
}

DetailCache::DetailCache(std::string base) : base_(std::move(base)) {}

bool DetailCache::is_module_loaded(std::string_view module) const {
    std::lock_guard lock(mutex_);
    return modules_.contains(std::string(module));
}

std::size_t DetailCache::loaded_module_count() const {
    std::lock_guard lock(mutex_);
    return modules_.size();
}

std::vector<std::string> DetailCache::loaded_modules() const {
    std::lock_guard lock(mutex_);
    std::vector<std::string> names;
    names.reserve(modules_.size());
    for (const auto& [name, _] : modules_) {
        names.push_back(name);
    }
    return names;
}

std::optional<std::optional<FunctionDetail>> DetailCache::get_if_module_loaded(std::string_view module, std::string_view name) const {
    std::lock_guard lock(mutex_);
    const auto found = modules_.find(std::string(module));
    if (found == modules_.end()) {
        return std::nullopt;
    }
    const auto detail = found->second.find(std::string(name));
    if (detail == found->second.end()) {
        return std::optional<FunctionDetail>{};
    }
    return detail->second;
}

Result<std::unordered_map<std::string, FunctionDetail>> parse_detail_chunk(std::string_view text) {
    try {
        const auto json = nlohmann::json::parse(text);
        std::unordered_map<std::string, FunctionDetail> map;
        if (!json.is_object()) {
            return map;
        }
        for (auto it = json.begin(); it != json.end(); ++it) {
            if (!it.value().is_object()) {
                continue;
            }
            auto detail = parse_function_detail_json(it.value().dump());
            if (detail.ok()) {
                map.emplace(it.key(), std::move(detail.value()));
            }
        }
        return map;
    } catch (const std::exception& error) {
        return Result<std::unordered_map<std::string, FunctionDetail>>::failure(std::string("parse detail chunk: ") + error.what());
    }
}

Result<void> DetailCache::ensure_module(const HttpClient& client, std::string_view module) {
    {
        std::lock_guard lock(mutex_);
        if (modules_.contains(std::string(module))) {
            return Result<void>::success();
        }
    }
    const std::string location = base_ + std::string(module) + ".json";
    std::unordered_map<std::string, FunctionDetail> map;
    if (starts_with(location, "http://") || starts_with(location, "https://")) {
        auto response = client.get(location);
        if (response.ok() && response.value().ok()) {
            auto parsed = parse_detail_chunk(response.value().body);
            if (parsed.ok()) {
                map = std::move(parsed.value());
            }
        }
    } else {
        const auto path = path_from_utf8(location);
        if (std::filesystem::exists(path)) {
            auto text = read_text_file(path);
            if (!text.ok()) {
                return Result<void>::failure(text.message());
            }
            auto parsed = parse_detail_chunk(text.value());
            if (!parsed.ok()) {
                return Result<void>::failure(parsed.message());
            }
            map = std::move(parsed.value());
        }
    }
    std::lock_guard lock(mutex_);
    modules_.insert_or_assign(std::string(module), std::move(map));
    return Result<void>::success();
}

Result<std::optional<FunctionDetail>> DetailCache::load_function(const HttpClient& client, std::string_view module, std::string_view name) {
    auto ensured = ensure_module(client, module);
    if (!ensured.ok()) {
        return Result<std::optional<FunctionDetail>>::failure(ensured.message());
    }
    std::lock_guard lock(mutex_);
    const auto found = modules_.find(std::string(module));
    if (found == modules_.end()) {
        return std::optional<FunctionDetail>{};
    }
    const auto detail = found->second.find(std::string(name));
    if (detail == found->second.end()) {
        return std::optional<FunctionDetail>{};
    }
    return std::optional<FunctionDetail>{detail->second};
}

std::optional<std::filesystem::path> find_local_atlas(const std::filesystem::path& root) {
    static constexpr const char* names[] = {"data/lagoon-db.json", "lagoon-db.json", "docs/lagoon-db.json"};
    for (const char* name : names) {
        const auto path = root / name;
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error)) {
            return path;
        }
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> find_local_atlas_above(const std::filesystem::path& start) {
    std::error_code error;
    auto dir = std::filesystem::weakly_canonical(start, error);
    if (error) {
        dir = start;
    }
    if (std::filesystem::is_regular_file(dir, error)) {
        dir = dir.parent_path();
    }
    for (int depth = 0; depth < 8 && !dir.empty(); ++depth) {
        if (auto found = find_local_atlas(dir)) {
            return found;
        }
        const auto parent = dir.parent_path();
        if (parent == dir) {
            break;
        }
        dir = parent;
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> this_executable() {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        return std::nullopt;
    }
    buffer.resize(length);
    return std::filesystem::path(buffer);
#elif defined(__APPLE__)
    char small[1024];
    uint32_t size = sizeof(small);
    if (_NSGetExecutablePath(small, &size) == 0) {
        return std::filesystem::path(small);
    }
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        return std::nullopt;
    }
    return std::filesystem::path(buffer.c_str());
#else
    std::error_code error;
    auto path = std::filesystem::read_symlink("/proc/self/exe", error);
    if (error) {
        return std::nullopt;
    }
    return path;
#endif
}

std::optional<std::filesystem::path> find_project_atlas() {
    if (const auto executable = this_executable()) {
        if (auto found = find_local_atlas_above(*executable)) {
            return found;
        }
    }
    std::error_code error;
    const auto cwd = std::filesystem::current_path(error);
    if (error) {
        return std::nullopt;
    }
    return find_local_atlas_above(cwd);
}

std::filesystem::path checkout_for_atlas(const std::filesystem::path& atlas) {
    std::error_code error;
    const auto absolute = std::filesystem::weakly_canonical(atlas, error);
    const auto file = error ? atlas : absolute;
    const auto parent = file.parent_path();
    const auto folder = ascii_lower(parent.filename().string());
    if (folder == "data" || folder == "docs") {
        const auto root = parent.parent_path();
        if (!root.empty()) {
            return root;
        }
    }
    return parent.empty() ? std::filesystem::path(".") : parent;
}

}  // namespace chaos
