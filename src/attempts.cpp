#include "chaos/attempts.hpp"

#include "chaos/util.hpp"

#include <nlohmann/json.hpp>

namespace chaos {
namespace {

std::optional<std::string> opt_string(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null() || !object.at(key).is_string()) {
        return std::nullopt;
    }
    return object.at(key).get<std::string>();
}

std::optional<std::uint64_t> opt_u64(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null() || !object.at(key).is_number()) {
        return std::nullopt;
    }
    if (object.at(key).is_number_unsigned()) {
        return object.at(key).get<std::uint64_t>();
    }
    if (object.at(key).is_number_integer() && object.at(key).get<std::int64_t>() >= 0) {
        return static_cast<std::uint64_t>(object.at(key).get<std::int64_t>());
    }
    return std::nullopt;
}

std::optional<bool> opt_bool(const nlohmann::json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null() || !object.at(key).is_boolean()) {
        return std::nullopt;
    }
    return object.at(key).get<bool>();
}

const std::vector<AttemptRecord> kEmptyAttempts;

}  // namespace

std::optional<std::string> AttemptRecord::function_id_trimmed() const {
    if (!function_id) {
        return std::nullopt;
    }
    const std::string trimmed = trim_copy(*function_id);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    return trimmed;
}

std::optional<std::string> AttemptRecord::attempt_id_trimmed() const {
    if (!attempt_id) {
        return std::nullopt;
    }
    const std::string trimmed = trim_copy(*attempt_id);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    return trimmed;
}

std::string AttemptRecord::short_id(std::string_view id) {
    const std::string trimmed = trim_copy(id);
    if (trimmed.size() <= 10) {
        return trimmed;
    }
    return trimmed.substr(0, 8) + "…";
}

std::string AttemptRecord::summary_line() const {
    std::vector<std::string> bits;
    bits.push_back(status.value_or("?"));
    if (divergences) {
        bits.push_back("div=" + format_u64(*divergences));
    }
    if (improved_near_miss == true) {
        bits.push_back("improved");
    }
    if (kind && !kind->empty()) {
        bits.push_back(*kind);
    }
    if (model && !model->empty()) {
        bits.push_back(*model);
    }
    if (harness && !harness->empty()) {
        bits.push_back(*harness);
    }
    if (author && !author->empty()) {
        bits.push_back("by=" + *author);
    }
    std::vector<std::string> draft;
    if (used_near_miss_draft == true) {
        draft.emplace_back("nm");
    }
    if (used_ghidra_draft == true) {
        draft.emplace_back("gh");
    }
    if (!draft.empty()) {
        bits.push_back("drafts=" + join_strings(draft, "+"));
    }
    return join_strings(bits, " · ");
}

const std::vector<AttemptRecord>& AttemptLog::attempts_for(std::string_view function_id) const {
    const auto found = by_function.find(std::string(function_id));
    if (found == by_function.end()) {
        return kEmptyAttempts;
    }
    return found->second;
}

AttemptLog AttemptLog::load_from_local_repo(const std::filesystem::path* local_repo) {
    if (local_repo == nullptr) {
        return {};
    }
    return load_path(*local_repo / "config" / "match_attempts.jsonl");
}

AttemptLog AttemptLog::load_path(const std::filesystem::path& path) {
    auto text = read_text_file(path);
    if (!text.ok()) {
        return {};
    }
    AttemptLog log;
    log.path = path;
    std::size_t start = 0;
    const std::string& body = text.value();
    while (start <= body.size()) {
        auto end = body.find('\n', start);
        auto line = body.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        line = trim_copy(line);
        if (!line.empty()) {
            try {
                const auto json = nlohmann::json::parse(line);
                AttemptRecord record;
                if (json.contains("schemaVersion") && json.at("schemaVersion").is_number_unsigned()) {
                    record.schema_version = json.at("schemaVersion").get<std::uint32_t>();
                }
                record.function_id = opt_string(json, "functionId");
                record.attempt_id = opt_string(json, "attemptId");
                record.parent_attempt_id = opt_string(json, "parentAttemptId");
                record.module = opt_string(json, "module");
                record.name = opt_string(json, "name");
                record.status = opt_string(json, "status");
                record.kind = opt_string(json, "kind");
                record.model = opt_string(json, "model");
                record.reasoning = opt_string(json, "reasoning");
                record.harness = opt_string(json, "harness");
                record.author = opt_string(json, "author");
                record.divergences = opt_u64(json, "divergences");
                record.prev_best_divergences = opt_u64(json, "prevBestDivergences");
                record.improved_near_miss = opt_bool(json, "improvedNearMiss");
                record.note = opt_string(json, "note");
                record.used_near_miss_draft = opt_bool(json, "usedNearMissDraft");
                record.used_ghidra_draft = opt_bool(json, "usedGhidraDraft");
                if (const auto id = record.function_id_trimmed()) {
                    log.by_function[*id].push_back(std::move(record));
                }
            } catch (...) {
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return log;
}

std::vector<std::string> AttemptLog::format_tree_lines(std::string_view function_id, std::size_t max_nodes) const {
    const auto& records = attempts_for(function_id);
    if (records.empty()) {
        return {};
    }
    std::unordered_map<std::string, std::size_t> by_id;
    for (std::size_t i = 0; i < records.size(); ++i) {
        if (const auto id = records[i].attempt_id_trimmed()) {
            by_id.emplace(*id, i);
        }
    }
    std::unordered_map<std::string, std::vector<std::size_t>> children;
    std::vector<std::size_t> roots;
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto parent = records[i].parent_attempt_id ? trim_copy(*records[i].parent_attempt_id) : std::string{};
        if (!parent.empty() && by_id.contains(parent)) {
            children[parent].push_back(i);
        } else {
            roots.push_back(i);
        }
    }
    std::vector<std::string> out;
    out.push_back("attempt tree (" + std::to_string(records.size()) + " tries · local match_attempts.jsonl):");
    std::size_t shown = 0;
    std::vector<std::pair<std::size_t, std::size_t>> pending;
    for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
        pending.emplace_back(*it, 0);
    }
    while (!pending.empty()) {
        const auto [index, depth] = pending.back();
        pending.pop_back();
        if (shown >= max_nodes) {
            out.push_back("  … +" + std::to_string(records.size() - shown) + " more tries (open config/match_attempts.jsonl)");
            break;
        }
        const auto& record = records[index];
        const std::string aid = record.attempt_id_trimmed().value_or("?");
        const std::string indent(static_cast<std::size_t>(depth + 1) * 2, ' ');
        const char* branch = depth == 0 ? "●" : "└";
        out.push_back(indent + branch + " " + AttemptRecord::short_id(aid) + "  " + record.summary_line());
        if (record.note) {
            const std::string note = trim_copy(*record.note);
            if (!note.empty()) {
                const std::string clipped = note.size() > 72 ? note.substr(0, 70) + "…" : note;
                out.push_back(indent + "    note: " + clipped);
            }
        }
        ++shown;
        if (const auto id = record.attempt_id_trimmed()) {
            const auto kids = children.find(*id);
            if (kids != children.end()) {
                for (auto it = kids->second.rbegin(); it != kids->second.rend(); ++it) {
                    pending.emplace_back(*it, depth + 1);
                }
            }
        }
    }
    return out;
}

bool lock_is_mine(std::string_view lock_handle, const std::string* my_handle) {
    if (my_handle == nullptr) {
        return false;
    }
    const std::string me = trim_copy(*my_handle);
    if (me.empty()) {
        return false;
    }
    const std::string lock = trim_copy(lock_handle);
    if (lock.empty()) {
        return false;
    }
    if (iequals(lock, me)) {
        return true;
    }
    const std::string lock_lc = ascii_lower(lock);
    const std::string me_lc = ascii_lower(me);
    if (starts_with(lock_lc, me_lc + "/") || starts_with(lock_lc, me_lc + " (")) {
        return true;
    }
    std::string first;
    for (char ch : lock_lc) {
        if (ch == ' ' || ch == '/' || ch == '(' || ch == '[') {
            break;
        }
        first.push_back(ch);
    }
    return first == me_lc;
}

}  // namespace chaos
