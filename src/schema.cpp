#include "chaos/schema.hpp"

#include "chaos/util.hpp"

#include <nlohmann/json.hpp>

#include <cmath>

namespace chaos {
namespace {

std::optional<std::string> json_string(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null()) {
        return std::nullopt;
    }
    if (!object.at(key).is_string()) {
        return std::nullopt;
    }
    return object.at(key).get<std::string>();
}

std::string json_string_or_empty(const nlohmann::json& object, const char* key) {
    return json_string(object, key).value_or("");
}

std::optional<std::uint64_t> json_u64(const nlohmann::json& value) {
    if (value.is_number_unsigned()) {
        return value.get<std::uint64_t>();
    }
    if (value.is_number_integer()) {
        const auto signed_value = value.get<std::int64_t>();
        if (signed_value < 0) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(signed_value);
    }
    if (value.is_number_float()) {
        const double number = value.get<double>();
        if (number < 0.0) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(number);
    }
    if (value.is_string()) {
        return parse_u64_flexible(value.get<std::string>());
    }
    return std::nullopt;
}

std::optional<std::uint64_t> json_u64_key(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null()) {
        return std::nullopt;
    }
    return json_u64(object.at(key));
}

std::optional<double> json_f64_key(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null()) {
        return std::nullopt;
    }
    const auto& value = object.at(key);
    if (value.is_number()) {
        return value.get<double>();
    }
    return std::nullopt;
}

std::optional<bool> json_bool_key(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null()) {
        return std::nullopt;
    }
    if (object.at(key).is_boolean()) {
        return object.at(key).get<bool>();
    }
    if (object.at(key).is_number_integer()) {
        const auto number = object.at(key).get<std::int64_t>();
        if (number == 0) {
            return false;
        }
        if (number == 1) {
            return true;
        }
    }
    return std::nullopt;
}

std::optional<std::vector<std::string>> json_string_array(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null()) {
        return std::nullopt;
    }
    if (!object.at(key).is_array()) {
        return std::nullopt;
    }
    std::vector<std::string> out;
    for (const auto& item : object.at(key)) {
        if (item.is_string()) {
            out.push_back(item.get<std::string>());
        }
    }
    return out;
}

void take_opt(std::optional<std::string>& destination, const std::optional<std::string>& source) {
    if (source && !trim_copy(*source).empty()) {
        destination = source;
    }
}

ProjectConfig project_from_json(const nlohmann::json& object) {
    ProjectConfig project;
    project.name = json_string_or_empty(object, "name");
    project.title = json_string(object, "title");
    project.tagline = json_string(object, "tagline");
    project.github = json_string_or_empty(object, "github");
    project.compiler = json_string(object, "compiler");
    project.cpp_note = json_string(object, "cppNote");
    project.setup = json_string(object, "setup");
    project.verify_command = json_string(object, "verifyCommand");
    project.read_first = json_string(object, "readFirst");
    project.rules = json_string(object, "rules");
    project.near_miss_note = json_string(object, "nearMissNote");
    project.data_url = json_string(object, "dataUrl");
    project.claims_api = json_string(object, "claimsApi");
    project.claims_auth_url = json_string(object, "claimsAuthUrl");
    project.discord = json_string(object, "discord");
    return project;
}

MatchProvenance provenance_from_json(const nlohmann::json& object) {
    MatchProvenance provenance;
    const auto kind = json_string_or_empty(object, "kind");
    if (iequals(kind, "ai")) {
        provenance.kind = ProvenanceKind::Ai;
        provenance.model = json_string_or_empty(object, "model");
        provenance.reasoning = json_string(object, "reasoning");
        provenance.harness = json_string(object, "harness");
        provenance.by = json_string(object, "by");
    } else {
        provenance.kind = ProvenanceKind::Human;
        provenance.by = json_string(object, "by");
        provenance.note = json_string(object, "note");
    }
    return provenance;
}

ChaosFunction function_from_json(const nlohmann::json& object) {
    ChaosFunction function;
    function.id = json_string_or_empty(object, "id");
    function.module = json_string_or_empty(object, "module");
    function.name = json_string_or_empty(object, "name");
    function.addr = json_u64_key(object, "addr").value_or(0);
    function.size = json_u64_key(object, "size").value_or(0);
    function.matched = json_bool_key(object, "matched").value_or(false);
    function.src_path = json_string(object, "srcPath");
    function.author = json_string(object, "author");
    function.div = json_u64_key(object, "div");
    function.cat = json_string(object, "cat");
    function.floor = json_string(object, "floor");
    function.sim = json_f64_key(object, "sim");
    function.sibling = json_string(object, "sibling");
    if (object.contains("matchProvenance") && object.at("matchProvenance").is_object()) {
        function.match_provenance = provenance_from_json(object.at("matchProvenance"));
    }
    return function;
}

}  // namespace

std::string MatchProvenance::summary() const {
    if (kind == ProvenanceKind::Human) {
        if (note && !note->empty()) {
            return "human · " + *note;
        }
        return "human";
    }
    std::string text = "ai · model=" + model;
    if (reasoning && !reasoning->empty()) {
        text += " · reasoning=" + *reasoning;
    }
    if (harness && !harness->empty()) {
        text += " · harness=" + *harness;
    }
    return text;
}

bool MatchProvenance::is_complete() const {
    if (kind == ProvenanceKind::Human) {
        return true;
    }
    const bool reasoning_ok = reasoning && !trim_copy(*reasoning).empty();
    const bool harness_ok = harness && !trim_copy(*harness).empty();
    return !trim_copy(model).empty() && reasoning_ok && harness_ok;
}

bool MatchProvenance::operator==(const MatchProvenance& other) const {
    return kind == other.kind && model == other.model && reasoning == other.reasoning && harness == other.harness && by == other.by &&
           note == other.note;
}

std::optional<ProjectConfig> ProjectConfig::load_from_local_repo(const std::filesystem::path& local_repo) {
    for (const char* relative : local_config_rel_paths) {
        const auto path = local_repo / path_from_utf8(relative);
        const auto text = read_text_file(path);
        if (!text.ok()) {
            continue;
        }
        auto parsed = parse_project_config_json(text.value());
        if (parsed.ok()) {
            return std::move(parsed.value());
        }
    }
    return std::nullopt;
}

void ProjectConfig::overlay_nonempty(const ProjectConfig& other) {
    if (!other.name.empty()) {
        name = other.name;
    }
    if (!other.github.empty()) {
        github = other.github;
    }
    take_opt(title, other.title);
    take_opt(tagline, other.tagline);
    take_opt(compiler, other.compiler);
    take_opt(cpp_note, other.cpp_note);
    take_opt(setup, other.setup);
    take_opt(verify_command, other.verify_command);
    take_opt(read_first, other.read_first);
    take_opt(rules, other.rules);
    take_opt(near_miss_note, other.near_miss_note);
    take_opt(data_url, other.data_url);
    take_opt(claims_api, other.claims_api);
    take_opt(claims_auth_url, other.claims_auth_url);
    take_opt(discord, other.discord);
}

ProjectConfig ProjectConfig::resolve_for_prompt(const ProjectConfig& atlas, const std::filesystem::path* local_repo) {
    ProjectConfig out = atlas;
    if (local_repo != nullptr) {
        if (const auto local = load_from_local_repo(*local_repo)) {
            out.overlay_nonempty(*local);
        }
    }
    return out;
}

double ChaosDb::match_pct_functions() const {
    if (stats.total_functions == 0) {
        return 0.0;
    }
    return (static_cast<double>(stats.matched_functions) / static_cast<double>(stats.total_functions)) * 100.0;
}

double ChaosDb::match_pct_bytes() const {
    if (stats.total_bytes == 0) {
        return 0.0;
    }
    return (static_cast<double>(stats.matched_bytes) / static_cast<double>(stats.total_bytes)) * 100.0;
}

std::string ChaosDb::project_name() const {
    if (project && !project->name.empty()) {
        return project->name;
    }
    return "unknown";
}

const ChaosFunction* ChaosDb::find_by_id(std::string_view id) const {
    for (const auto& function : functions) {
        if (function.id == id) {
            return &function;
        }
    }
    return nullptr;
}

const ChaosFunction* ChaosDb::find_by_name(std::string_view name) const {
    for (const auto& function : functions) {
        if (function.name == name) {
            return &function;
        }
    }
    return nullptr;
}

Result<ProjectConfig> parse_project_config_json(std::string_view text) {
    try {
        const auto json = nlohmann::json::parse(text);
        if (!json.is_object()) {
            return Result<ProjectConfig>::failure("project config is not an object");
        }
        return project_from_json(json);
    } catch (const std::exception& error) {
        return Result<ProjectConfig>::failure(error.what());
    }
}

Result<ChaosDb> parse_lagoon_db_json(std::string_view text) {
    try {
        const auto json = nlohmann::json::parse(text);
        if (!json.is_object() || !json.contains("stats") || !json.at("stats").is_object()) {
            return Result<ChaosDb>::failure("parse lagoon-db.json");
        }
        ChaosDb db;
        db.generated_at = json_string_or_empty(json, "generatedAt");
        if (json.contains("project") && json.at("project").is_object()) {
            db.project = project_from_json(json.at("project"));
        }
        const auto& stats = json.at("stats");
        db.stats.total_functions = json_u64_key(stats, "totalFunctions").value_or(0);
        db.stats.matched_functions = json_u64_key(stats, "matchedFunctions").value_or(0);
        db.stats.total_bytes = json_u64_key(stats, "totalBytes").value_or(0);
        db.stats.matched_bytes = json_u64_key(stats, "matchedBytes").value_or(0);
        db.stats.module_count = json_u64_key(stats, "moduleCount").value_or(0);
        if (json.contains("functions") && json.at("functions").is_array()) {
            for (const auto& item : json.at("functions")) {
                if (item.is_object()) {
                    db.functions.push_back(function_from_json(item));
                }
            }
        }
        if (json.contains("data") && json.at("data").is_array()) {
            for (const auto& item : json.at("data")) {
                if (item.is_object()) {
                    db.data.push_back(function_from_json(item));
                }
            }
        }
        return db;
    } catch (const std::exception& error) {
        return Result<ChaosDb>::failure(std::string("parse lagoon-db.json: ") + error.what());
    }
}

Result<FunctionDetail> parse_function_detail_json(std::string_view text) {
    try {
        const auto json = nlohmann::json::parse(text);
        if (!json.is_object()) {
            return Result<FunctionDetail>::failure("detail is not an object");
        }
        FunctionDetail detail;
        detail.callees = json_string_array(json, "callees");
        detail.called_by = json_string_array(json, "calledBy");
        detail.disasm = json_string_array(json, "disasm");
        detail.pool = json_string_array(json, "pool");
        detail.draft = json_string(json, "draft");
        detail.draft_div = json_u64_key(json, "draftDiv");
        return detail;
    } catch (const std::exception& error) {
        return Result<FunctionDetail>::failure(error.what());
    }
}

std::string match_provenance_to_json(const MatchProvenance& value) {
    nlohmann::json json = nlohmann::json::object();
    if (value.kind == ProvenanceKind::Ai) {
        json["kind"] = "ai";
        json["model"] = value.model;
        if (value.reasoning) {
            json["reasoning"] = *value.reasoning;
        }
        if (value.harness) {
            json["harness"] = *value.harness;
        }
        if (value.by) {
            json["by"] = *value.by;
        }
    } else {
        json["kind"] = "human";
        if (value.by) {
            json["by"] = *value.by;
        }
        if (value.note) {
            json["note"] = *value.note;
        }
    }
    return json.dump();
}

Result<MatchProvenance> match_provenance_from_json(std::string_view text) {
    try {
        const auto json = nlohmann::json::parse(text);
        if (!json.is_object()) {
            return Result<MatchProvenance>::failure("provenance is not an object");
        }
        return provenance_from_json(json);
    } catch (const std::exception& error) {
        return Result<MatchProvenance>::failure(error.what());
    }
}

std::string fill_template(std::string_view text, const ProjectConfig& project, const ChaosFunction& fn) {
    std::string out(text);
    const auto replace_all = [&out](std::string_view key, std::string_view value) {
        std::string next;
        std::size_t start = 0;
        while (start < out.size()) {
            const auto pos = out.find(key, start);
            if (pos == std::string::npos) {
                next.append(out.substr(start));
                break;
            }
            next.append(out.substr(start, pos - start));
            next.append(value);
            start = pos + key.size();
        }
        out = std::move(next);
    };
    replace_all("{github}", project.github);
    replace_all("{name}", fn.name);
    replace_all("{module}", fn.module);
    replace_all("{addr}", format_u64(fn.addr));
    replace_all("{addrHex}", format_hex(fn.addr));
    replace_all("{size}", format_u64(fn.size));
    replace_all("{sizeHex}", format_hex(fn.size));
    return out;
}

}  // namespace chaos
