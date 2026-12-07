#include "chaos/projects.hpp"

#include "chaos/discover.hpp"
#include "chaos/templates.hpp"
#include "chaos/util.hpp"

#include <toml++/toml.hpp>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace chaos {
namespace {

std::string toml_basic(std::string_view text) {
    std::string out = "\"";
    for (char raw : text) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ch == '\\' || ch == '"') {
            out.push_back('\\');
            out.push_back(static_cast<char>(ch));
        } else if (ch == '\n') {
            out += "\\n";
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    out.push_back('"');
    return out;
}

std::string clean_id_slug(std::string_view base_in) {
    std::string base(base_in);
    while (ends_with(base, ".git")) {
        base.resize(base.size() - 4);
    }
    std::string id;
    id.reserve(base.size());
    for (char raw : base) {
        const auto ch = static_cast<unsigned char>(raw);
        if (std::isalnum(ch) || ch == '-' || ch == '_') {
            id.push_back(static_cast<char>(std::tolower(ch)));
        } else {
            id.push_back('-');
        }
    }
    while (id.find("--") != std::string::npos) {
        const auto pos = id.find("--");
        id.replace(pos, 2, "-");
    }
    while (!id.empty() && id.front() == '-') {
        id.erase(id.begin());
    }
    while (!id.empty() && id.back() == '-') {
        id.pop_back();
    }
    if (id.empty()) {
        id = "project";
    }
    if (id.size() > 48) {
        id.resize(48);
    }
    return id;
}

std::optional<std::string> raw_repo_name(std::string_view source) {
    constexpr std::string_view https = "https://raw.githubusercontent.com/";
    constexpr std::string_view http = "http://raw.githubusercontent.com/";
    std::string_view rest = source;
    if (starts_with(rest, https)) {
        rest.remove_prefix(https.size());
    } else if (starts_with(rest, http)) {
        rest.remove_prefix(http.size());
    } else {
        return std::nullopt;
    }
    const auto first = rest.find('/');
    if (first == std::string_view::npos) {
        return std::nullopt;
    }
    rest.remove_prefix(first + 1);
    const auto second = rest.find('/');
    const auto name = std::string(second == std::string_view::npos ? rest : rest.substr(0, second));
    if (name.empty()) {
        return std::string("project");
    }
    return name;
}

Result<std::vector<ProjectProfile>> load_projects_file(const std::filesystem::path& path) {
    auto text = read_text_file(path);
    if (!text) {
        std::error_code error;
        if (!std::filesystem::exists(path, error)) {
            return std::vector<ProjectProfile>{};
        }
        return Result<std::vector<ProjectProfile>>::failure(text.message());
    }
    try {
        std::vector<ProjectProfile> projects;
        const auto table = toml::parse(text.value());
        const auto* array = table["projects"].as_array();
        if (array == nullptr) {
            return projects;
        }
        for (const auto& node : *array) {
            const auto* row = node.as_table();
            if (row == nullptr) {
                continue;
            }
            ProjectProfile profile;
            profile.id = (*row)["id"].value_or(std::string());
            profile.name = (*row)["name"].value_or(profile.id);
            profile.source = (*row)["source"].value_or(std::string());
            if (auto branch = (*row)["branch"].value<std::string>(); branch && !branch->empty()) {
                profile.branch = *branch;
            }
            if (auto convention = (*row)["convention"].value<std::string>()) {
                profile.convention = parse_convention(*convention).value_or(Convention::Default);
            }
            if (auto local = (*row)["local_repo"].value<std::string>(); local && !local->empty()) {
                profile.local_repo = *local;
            }
            if (auto atlas = (*row)["atlas_url"].value<std::string>(); atlas && !atlas->empty()) {
                profile.atlas_url = *atlas;
            }
            if (!profile.id.empty()) {
                projects.push_back(std::move(profile));
            }
        }
        return projects;
    } catch (const std::exception& error) {
        return Result<std::vector<ProjectProfile>>::failure("parse " + path_to_utf8(path) + ": " + error.what());
    }
}

std::string projects_toml(const std::vector<ProjectProfile>& projects) {
    std::ostringstream out;
    for (const auto& project : projects) {
        out << "[[projects]]\n";
        out << "id = " << toml_basic(project.id) << '\n';
        out << "name = " << toml_basic(project.name) << '\n';
        out << "source = " << toml_basic(project.source) << '\n';
        if (project.branch) {
            out << "branch = " << toml_basic(*project.branch) << '\n';
        }
        out << "convention = " << toml_basic(convention_label(project.convention)) << '\n';
        if (project.local_repo) {
            out << "local_repo = " << toml_basic(*project.local_repo) << '\n';
        }
        if (project.atlas_url) {
            out << "atlas_url = " << toml_basic(*project.atlas_url) << '\n';
        }
        out << '\n';
    }
    return out.str();
}

}  // namespace

Result<std::string> sanitize_project_id(std::string_view raw) {
    const std::string text = trim_copy(raw);
    if (text.empty()) {
        return Result<std::string>::failure("project id is empty");
    }
    if (text.size() > 64) {
        return Result<std::string>::failure("project id too long (max 64)");
    }
    if (!std::isalnum(static_cast<unsigned char>(text.front()))) {
        return Result<std::string>::failure("project id must start with a letter or digit");
    }
    for (std::size_t index = 1; index < text.size(); ++index) {
        const auto ch = static_cast<unsigned char>(text[index]);
        if (!std::isalnum(ch) && text[index] != '-' && text[index] != '_') {
            return Result<std::string>::failure("project id may only contain letters, digits, '-' and '_'");
        }
    }
    return text;
}

ProjectStore ProjectStore::load() { return load_from_home(chaos_home()); }

ProjectStore ProjectStore::load_from_home(const std::filesystem::path& home) {
    ProjectStore store;
    store.path = home / "projects.toml";
    store.config_path = home / "config.toml";
    auto loaded = load_projects_file(store.path);
    if (!loaded) {
        store.load_error = loaded.message();
    } else {
        store.projects = std::move(loaded.value());
    }
    const auto config = load_user_config(store.config_path);
    if (config.active_project) {
        for (const auto& project : store.projects) {
            if (project.id == *config.active_project) {
                store.active_id = config.active_project;
                break;
            }
        }
    }
    return store;
}

void ProjectStore::reload() { *this = load(); }

const ProjectProfile* ProjectStore::get(std::string_view id) const {
    for (const auto& project : projects) {
        if (project.id == id) {
            return &project;
        }
    }
    return nullptr;
}

std::optional<std::size_t> ProjectStore::index_of(std::string_view id) const {
    for (std::size_t index = 0; index < projects.size(); ++index) {
        if (projects[index].id == id) {
            return index;
        }
    }
    return std::nullopt;
}

Result<void> ProjectStore::save() const {
    if (!load_error.empty()) {
        return Result<void>::failure(load_error);
    }
    return write_text_file(path, projects_toml(projects));
}

Result<void> ProjectStore::set_active(const std::string* id) {
    if (!load_error.empty()) {
        return Result<void>::failure(load_error);
    }
    if (id != nullptr && get(*id) == nullptr) {
        return Result<void>::failure("unknown project id '" + *id + "'");
    }
    active_id = id != nullptr ? std::optional<std::string>(*id) : std::nullopt;
    auto config = load_user_config(config_path);
    config.active_project = active_id;
    return save_user_config(config_path, config);
}

Result<void> ProjectStore::upsert(ProjectProfile profile) {
    if (!load_error.empty()) {
        return Result<void>::failure(load_error);
    }
    auto clean = sanitize_project_id(profile.id);
    if (!clean) {
        return Result<void>::failure(clean.message());
    }
    profile.id = clean.value();
    bool replaced = false;
    for (auto& slot : projects) {
        if (slot.id == profile.id) {
            slot = profile;
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        projects.push_back(std::move(profile));
    }
    std::sort(projects.begin(), projects.end(), [](const ProjectProfile& lhs, const ProjectProfile& rhs) { return lhs.id < rhs.id; });
    return save();
}

Result<bool> ProjectStore::remove(std::string_view id) {
    if (!load_error.empty()) {
        return Result<bool>::failure(load_error);
    }
    const auto before = projects.size();
    projects.erase(std::remove_if(projects.begin(), projects.end(), [&](const ProjectProfile& project) { return project.id == id; }), projects.end());
    if (projects.size() == before) {
        return false;
    }
    if (active_id && *active_id == id) {
        active_id.reset();
        auto config = load_user_config(config_path);
        config.active_project.reset();
        auto saved = save_user_config(config_path, config);
        if (!saved) {
            return Result<bool>::failure(saved.message());
        }
    }
    auto saved = save();
    if (!saved) {
        return Result<bool>::failure(saved.message());
    }
    return true;
}

std::string ProjectStore::suggest_id(std::string_view source) {
    std::string text = trim_copy(source);
    while (!text.empty() && text.back() == '/') {
        text.pop_back();
    }
    if (const auto github = parse_github(text)) {
        return clean_id_slug(github->second);
    }
    if (const auto raw = raw_repo_name(text)) {
        return clean_id_slug(*raw);
    }
    if (ends_with(text, ".json")) {
        const auto path = path_from_utf8(text);
        const std::string stem = path_to_utf8(path.stem());
        std::string base = stem.empty() ? "project" : stem;
        if (iequals(base, "lagoon-db") || iequals(base, "lagoon_db")) {
            const auto parent = path.parent_path().filename();
            const std::string folder = path_to_utf8(parent);
            if (!folder.empty() && folder != "data" && folder != "lagoon-data") {
                base = folder;
            }
        }
        return clean_id_slug(base);
    }
    const std::string file = path_to_utf8(path_from_utf8(text).filename());
    return clean_id_slug(file.empty() ? "project" : file);
}

}  // namespace chaos
