#include "chaos/claims.hpp"

#include "chaos/discover.hpp"
#include "chaos/util.hpp"

#include <nlohmann/json.hpp>
#include <toml++/toml.hpp>

#include <cctype>
#include <sstream>

namespace chaos {
namespace {

std::filesystem::path chaos_home_path() { return chaos_home(); }

std::uint64_t addr_from_json(const nlohmann::json& value) {
    if (value.is_number_unsigned()) {
        return value.get<std::uint64_t>();
    }
    if (value.is_number_integer() && value.get<std::int64_t>() >= 0) {
        return static_cast<std::uint64_t>(value.get<std::int64_t>());
    }
    if (value.is_string()) {
        return parse_u64_flexible(value.get<std::string>()).value_or(0);
    }
    return 0;
}

Claim claim_from_json(const nlohmann::json& object) {
    Claim claim;
    claim.id = object.contains("id") && object.at("id").is_string() ? std::optional<std::string>(object.at("id").get<std::string>()) : std::nullopt;
    claim.module = object.contains("module") && object.at("module").is_string() ? object.at("module").get<std::string>() : "";
    if (object.contains("start")) {
        claim.start = addr_from_json(object.at("start"));
    }
    if (object.contains("end")) {
        claim.end = addr_from_json(object.at("end"));
    }
    if (object.contains("handle") && object.at("handle").is_string()) {
        claim.handle = object.at("handle").get<std::string>();
    }
    if (object.contains("note") && object.at("note").is_string()) {
        claim.note = object.at("note").get<std::string>();
    }
    return claim;
}

bool is_placeholder_cell(std::string_view text) {
    const std::string trimmed = trim_copy(text);
    if (trimmed.empty() || trimmed == "—" || trimmed == "–" || trimmed == "-") {
        return true;
    }
    for (char ch : trimmed) {
        if (ch != '-' && ch != ' ' && ch != '\t' && trimmed != "—" && trimmed != "–") {
            if (static_cast<unsigned char>(ch) != 0xE2) {
                bool dash = ch == '-' || ch == ' ' || ch == '\t';
                if (!dash) {
                    return false;
                }
            }
        }
    }
    for (char raw : trimmed) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ch != '-' && ch != ' ' && ch != '\t' && ch < 0x80) {
            return false;
        }
    }
    return true;
}

bool is_separator_cell(std::string_view text) {
    const std::string trimmed = trim_copy(text);
    if (trimmed.empty()) {
        return false;
    }
    for (char ch : trimmed) {
        if (ch != '-' && ch != ':') {
            return false;
        }
    }
    return true;
}

bool is_header_range_cell(std::string_view text) {
    const std::string trimmed = trim_copy(text);
    const std::string lower = ascii_lower(trimmed);
    return iequals(trimmed, "Range") || trimmed == "范围" || starts_with(lower, "range") || iequals(trimmed, "Module");
}

std::optional<std::string> extract_module(std::string_view text) {
    const std::string lower = ascii_lower(text);
    const auto ov = lower.find("ov");
    if (ov != std::string::npos && ov + 5 <= text.size()) {
        const std::string_view token = text.substr(ov, 5);
        if (iequals(token.substr(0, 2), "ov") && std::isdigit(static_cast<unsigned char>(token[2])) &&
            std::isdigit(static_cast<unsigned char>(token[3])) && std::isdigit(static_cast<unsigned char>(token[4]))) {
            return std::string(token.substr(0, 2)) + std::string(token.substr(2));
        }
    }
    if (lower.find("arm9") != std::string::npos) {
        return "arm9";
    }
    if (lower.find("arm7") != std::string::npos) {
        return "arm7";
    }
    return std::nullopt;
}

bool looks_like_module_cell(std::string_view text) {
    const std::string trimmed = trim_copy(text);
    if (trimmed.empty() || is_placeholder_cell(trimmed)) {
        return false;
    }
    if (extract_module(trimmed)) {
        return true;
    }
    const std::string lower = ascii_lower(trimmed);
    return lower == "arm7" || lower == "arm9" || starts_with(lower, "ov") ||
           (trimmed.find("0x") == std::string::npos && trimmed.find('(') == std::string::npos && trimmed.size() < 32);
}

std::optional<std::uint64_t> parse_hex(std::string_view text) {
    return parse_hex_token(text);
}

struct Span {
    std::optional<std::string> module_token;
    std::uint64_t start = 0;
    std::uint64_t size = 0;
    std::size_t next = 0;
};

std::optional<Span> parse_span_from(std::string_view text, std::size_t from) {
    if (from > text.size()) {
        return std::nullopt;
    }
    const auto rest = text.substr(from);
    auto open_rel = rest.find("(0x");
    if (open_rel == std::string_view::npos) {
        open_rel = rest.find("(0X");
    }
    if (open_rel == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t open_abs = from + open_rel;
    const std::size_t after_paren = open_abs + 1;
    if (after_paren >= text.size()) {
        return std::nullopt;
    }
    const auto close_rel = text.substr(after_paren).find(')');
    if (close_rel == std::string_view::npos) {
        return std::nullopt;
    }
    const auto inside = text.substr(after_paren, close_rel);
    const auto comma = inside.find(',');
    if (comma == std::string_view::npos) {
        return std::nullopt;
    }
    const auto addr = parse_hex(trim_copy(inside.substr(0, comma)));
    const auto after_comma = trim_copy(inside.substr(comma + 1));
    const auto size_l = ascii_lower(after_comma);
    const auto size_idx = size_l.find("size");
    if (!addr || size_idx == std::string::npos || size_idx + 4 > after_comma.size()) {
        return std::nullopt;
    }
    const auto size = parse_hex(trim_copy(after_comma.substr(size_idx + 4)));
    if (!size) {
        return std::nullopt;
    }
    Span span;
    span.start = *addr;
    span.size = *size;
    span.next = after_paren + close_rel + 1;
    const std::string prefix = trim_copy(text.substr(from, open_abs - from));
    if (!prefix.empty()) {
        const auto space = prefix.rfind(' ');
        span.module_token = space == std::string::npos ? prefix : prefix.substr(space + 1);
    }
    return span;
}

std::optional<std::pair<std::uint64_t, std::uint64_t>> parse_bare_range(std::string_view range) {
    std::vector<std::uint64_t> hexs;
    std::size_t index = 0;
    while (index < range.size()) {
        const auto rest = range.substr(index);
        auto rel = rest.find("0x");
        if (rel == std::string_view::npos) {
            rel = rest.find("0X");
        }
        if (rel != std::string_view::npos) {
            const std::size_t start = index + rel;
            std::size_t end = start + 2;
            while (end < range.size() && std::isxdigit(static_cast<unsigned char>(range[end]))) {
                ++end;
            }
            if (end > start + 2) {
                if (const auto value = parse_hex(range.substr(start, end - start))) {
                    hexs.push_back(*value);
                    index = end;
                    continue;
                }
            }
        }
        ++index;
    }
    if (hexs.size() >= 2) {
        return std::make_pair(hexs[0], hexs[1]);
    }
    return std::nullopt;
}

Result<WriteResponse> post_json(const HttpClient& client, std::string_view url, const ClaimsSession& session, const nlohmann::json& body) {
    std::vector<std::pair<std::string, std::string>> headers = {{"X-Api-Key", session.token}, {"Content-Type", "application/json"}};
    auto response = client.post_json(url, body.dump(), headers);
    if (!response.ok()) {
        return Result<WriteResponse>::failure(std::string("POST ") + std::string(url) + ": " + response.message());
    }
    if (response.value().status == 401) {
        return Result<WriteResponse>::failure("unauthorized (401): session/API key rejected or expired");
    }
    WriteResponse parsed;
    parsed.raw = response.value().body;
    try {
        const auto json = nlohmann::json::parse(response.value().body);
        if (json.contains("ok") && json.at("ok").is_boolean()) {
            parsed.ok = json.at("ok").get<bool>();
        }
        if (json.contains("error") && json.at("error").is_string()) {
            parsed.error = json.at("error").get<std::string>();
        }
        if (json.contains("claim") && json.at("claim").is_object()) {
            parsed.claim = claim_from_json(json.at("claim"));
        }
    } catch (...) {
        parsed.ok = response.value().ok();
        if (!response.value().ok()) {
            parsed.error = response.value().body;
        }
    }
    if (!response.value().ok() || parsed.ok == false) {
        return Result<WriteResponse>::failure(parsed.error.value_or("HTTP " + std::to_string(response.value().status) + ": " + response.value().body));
    }
    return parsed;
}

}  // namespace

bool ClaimsSession::ready() const { return !trim_copy(token).empty(); }

std::optional<ClaimsSession> ClaimsSession::from_env() {
    std::optional<std::string> token;
    for (const char* key : {"CHAOS_CLAIMS_SESSION", "CHAOS_CLAIMS_API_KEY", "CHAOS_CLAIMS_KEY"}) {
        if (auto value = env_var(key)) {
            if (!value->empty()) {
                token = std::move(value);
                break;
            }
        }
    }
    if (!token) {
        return std::nullopt;
    }
    ClaimsSession session;
    session.token = *token;
    session.handle = env_var("CHAOS_CLAIMS_HANDLE").value_or("chaos-viewer-user");
    return session;
}

std::optional<ClaimsSession> ClaimsSession::load() {
    if (auto env = from_env()) {
        return env;
    }
    const auto saved = load_saved_auth();
    if (!saved || trim_copy(saved->token).empty()) {
        return std::nullopt;
    }
    ClaimsSession session;
    session.token = saved->token;
    session.handle = trim_copy(saved->handle).empty() ? "chaos-viewer-user" : saved->handle;
    return session;
}

std::string normalize_claims_api_base(std::string_view api) {
    std::string out = trim_copy(api);
    while (!out.empty() && out.back() == '/') {
        out.pop_back();
    }
    return out;
}

std::filesystem::path claims_home_for_session() { return chaos_home(); }

std::optional<SavedClaimsAuth> load_saved_auth() {
    const auto path = chaos_home_path() / "claims-session.toml";
    auto text = read_text_file(path);
    if (!text.ok()) {
        return std::nullopt;
    }
    try {
        const auto table = toml::parse(text.value());
        SavedClaimsAuth saved;
        if (auto token = table["token"].value<std::string>()) {
            saved.token = *token;
        }
        if (auto handle = table["handle"].value<std::string>()) {
            saved.handle = *handle;
        }
        if (auto api = table["api"].value<std::string>()) {
            saved.api = *api;
        }
        if (auto claims = table["my_claims"].as_array()) {
            for (const auto& node : *claims) {
                const auto* row = node.as_table();
                if (row == nullptr) {
                    continue;
                }
                MyClaimRecord record;
                if (auto id = (*row)["id"].value<std::string>()) {
                    record.id = *id;
                }
                if (auto module = (*row)["module"].value<std::string>()) {
                    record.module = *module;
                }
                if (auto start = (*row)["start"].value<std::int64_t>()) {
                    record.start = static_cast<std::uint64_t>(*start);
                }
                if (auto end = (*row)["end"].value<std::int64_t>()) {
                    record.end = static_cast<std::uint64_t>(*end);
                }
                if (auto name = (*row)["name"].value<std::string>()) {
                    record.name = *name;
                }
                saved.my_claims.push_back(std::move(record));
            }
        }
        return saved;
    } catch (...) {
        return std::nullopt;
    }
}

Result<void> save_auth(const ClaimsSession& session, const std::string* api, const std::vector<MyClaimRecord>& my_claims) {
    const auto home = chaos_home_path();
    std::error_code error;
    std::filesystem::create_directories(home, error);
    if (error) {
        return Result<void>::failure("mkdir " + path_to_utf8(home));
    }
    toml::table table;
    table.insert("token", session.token);
    table.insert("handle", session.handle);
    if (api != nullptr) {
        table.insert("api", *api);
    } else if (const auto previous = load_saved_auth()) {
        if (previous->api) {
            table.insert("api", *previous->api);
        }
    }
    toml::array claims;
    for (const auto& record : my_claims) {
        toml::table row;
        row.insert("id", record.id);
        row.insert("module", record.module);
        row.insert("start", static_cast<std::int64_t>(record.start));
        row.insert("end", static_cast<std::int64_t>(record.end));
        row.insert("name", record.name);
        claims.push_back(std::move(row));
    }
    table.insert("my_claims", std::move(claims));
    std::ostringstream stream;
    stream << toml::toml_formatter{table};
    return write_text_file(home / "claims-session.toml", stream.str());
}

Result<void> clear_saved_auth() {
    const auto path = chaos_home_path() / "claims-session.toml";
    std::error_code error;
    std::filesystem::remove(path, error);
    if (error) {
        return Result<void>::failure("remove " + path_to_utf8(path));
    }
    return Result<void>::success();
}

std::vector<MyClaimRecord> load_my_claims() {
    const auto saved = load_saved_auth();
    if (!saved) {
        return {};
    }
    return saved->my_claims;
}

Result<void> open_in_browser(std::string_view url) {
#ifdef _WIN32
    const auto result = run_command(path_from_utf8("cmd"), {"/C", "start", "", std::string(url)}, nullptr, true);
    if (!result.ok()) {
        return Result<void>::failure("start " + std::string(url));
    }
    return Result<void>::success();
#elif defined(__APPLE__)
    const auto result = run_command(path_from_utf8("open"), {std::string(url)}, nullptr, true);
    if (!result.ok()) {
        return Result<void>::failure("open " + std::string(url));
    }
    return Result<void>::success();
#else
    for (const char* bin : {"xdg-open", "gio", "gnome-open"}) {
        const auto result = run_command(path_from_utf8(bin), {std::string(url)}, nullptr, true);
        if (result.ok()) {
            return Result<void>::success();
        }
    }
    return Result<void>::failure("could not open browser (tried xdg-open); visit: " + std::string(url));
#endif
}

Result<ClaimsSession> session_from_gh_cli(const ClaimsClient& client) {
    const auto output = run_command(path_from_utf8("gh"), {"auth", "token"}, nullptr, false);
    if (!output.ok()) {
        return Result<ClaimsSession>::failure("gh auth token failed: " + trim_copy(output.err));
    }
    const std::string token = trim_copy(output.out);
    if (token.empty()) {
        return Result<ClaimsSession>::failure("gh auth token returned empty");
    }
    return client.exchange_github_token(token);
}

ClaimsClient::ClaimsClient(HttpClient http, std::string claims_api) : base(normalize_claims_api_base(claims_api)), client(std::move(http)) {}

std::string ClaimsClient::origin() const {
    const auto index = base.find("/api/claims");
    if (index == std::string::npos) {
        return base;
    }
    std::string out = base.substr(0, index);
    while (!out.empty() && out.back() == '/') {
        out.pop_back();
    }
    return out;
}

Result<std::vector<Claim>> ClaimsClient::list() const {
    auto response = client.get(base);
    if (!response.ok()) {
        return Result<std::vector<Claim>>::failure(response.message());
    }
    if (!response.value().ok()) {
        return Result<std::vector<Claim>>::failure("HTTP error for " + base);
    }
    try {
        const auto json = nlohmann::json::parse(response.value().body);
        std::vector<Claim> claims;
        const nlohmann::json* array = nullptr;
        if (json.is_object() && json.contains("claims") && json.at("claims").is_array()) {
            array = &json.at("claims");
        } else if (json.is_array()) {
            array = &json;
        }
        if (array != nullptr) {
            for (const auto& item : *array) {
                if (item.is_object()) {
                    claims.push_back(claim_from_json(item));
                }
            }
        }
        return claims;
    } catch (const std::exception& error) {
        return Result<std::vector<Claim>>::failure(std::string("parse claims list JSON: ") + error.what());
    }
}

Result<std::string> ClaimsClient::instructions() const {
    const std::string url = base + "/instructions";
    auto response = client.get(url);
    if (response.ok() && response.value().ok()) {
        return response.value().body;
    }
    return "No instructions document at " + url +
           ".\nGeneric contract: GET " + base + " lists locks; POST " + base + "/try-lock, POST " + base +
           "/{id}/renew, POST " + base + "/{id}/release with X-Api-Key.\nSee docs/claims-api.md in chaos-viewer-cli.";
}

Result<WriteResponse> ClaimsClient::try_lock(const ClaimsSession& session, std::string_view module, std::uint64_t start, std::uint64_t end,
                                             const std::string* note) const {
    nlohmann::json body = {{"module", std::string(module)}, {"start", "0x" + format_hex(start)}, {"end", "0x" + format_hex(end)}, {"handle", session.handle}};
    if (note != nullptr) {
        body["note"] = *note;
    }
    return post_json(client, base + "/try-lock", session, body);
}

Result<WriteResponse> ClaimsClient::renew(const ClaimsSession& session, std::string_view claim_id) const {
    nlohmann::json body = {{"handle", session.handle}};
    return post_json(client, base + "/" + std::string(claim_id) + "/renew", session, body);
}

Result<WriteResponse> ClaimsClient::release(const ClaimsSession& session, std::string_view claim_id) const {
    nlohmann::json body = {{"handle", session.handle}};
    return post_json(client, base + "/" + std::string(claim_id) + "/release", session, body);
}

Result<ClaimsSession> ClaimsClient::exchange_github_token(std::string_view access_token) const {
    const std::string url = origin() + "/auth/github/token";
    nlohmann::json body = {{"accessToken", std::string(access_token)}};
    auto response = client.post_json(url, body.dump(), {{"Content-Type", "application/json"}});
    if (!response.ok()) {
        return Result<ClaimsSession>::failure(std::string("POST ") + url + ": " + response.message());
    }
    try {
        const auto json = nlohmann::json::parse(response.value().body);
        const bool failed = !response.value().ok() || (json.contains("ok") && json.at("ok").is_boolean() && json.at("ok").get<bool>() == false);
        if (failed) {
            std::string message = std::to_string(response.value().status);
            if (json.contains("error") && json.at("error").is_string()) {
                message = json.at("error").get<std::string>();
            }
            return Result<ClaimsSession>::failure("github token exchange failed: " + message);
        }
        if (!json.contains("session") || !json.at("session").is_string() || json.at("session").get<std::string>().empty()) {
            return Result<ClaimsSession>::failure("exchange response missing session");
        }
        ClaimsSession session;
        session.token = json.at("session").get<std::string>();
        session.handle = "chaos-viewer-user";
        if (json.contains("handle") && json.at("handle").is_string() && !json.at("handle").get<std::string>().empty()) {
            session.handle = json.at("handle").get<std::string>();
        }
        return session;
    } catch (const std::exception& error) {
        return Result<ClaimsSession>::failure(std::string("parse github token exchange response: ") + error.what());
    }
}

std::vector<Claim> parse_claims_md(std::string_view text) {
    std::vector<Claim> out;
    std::size_t start = 0;
    const std::string body(text);
    while (start <= body.size()) {
        const auto end = body.find('\n', start);
        std::string line = body.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const auto trimmed = trim_copy(line);
        if (!trimmed.empty() && trimmed.front() == '|') {
            std::vector<std::string> raw;
            std::size_t cursor = 0;
            while (cursor <= line.size()) {
                const auto bar = line.find('|', cursor);
                auto cell = line.substr(cursor, bar == std::string::npos ? std::string::npos : bar - cursor);
                raw.push_back(trim_copy(cell));
                if (bar == std::string::npos) {
                    break;
                }
                cursor = bar + 1;
            }
            if (raw.size() >= 5) {
                std::vector<std::string> cells(raw.begin() + 1, raw.end() - 1);
                if (cells.size() >= 4) {
                    std::string range;
                    std::string who;
                    std::string status;
                    const bool electro = cells.size() >= 5 && looks_like_module_cell(cells[0]) &&
                                         (cells[1].find("0x") != std::string::npos || cells[1].find("0X") != std::string::npos ||
                                          is_placeholder_cell(cells[1]));
                    if (electro) {
                        range = cells[1];
                        who = cells[2];
                        status = cells[4];
                    } else {
                        range = cells[0];
                        who = cells[1];
                        status = cells[3];
                    }
                    const std::string status_l = ascii_lower(status);
                    const bool done = status_l.find("done") != std::string::npos || status_l.find("merged") != std::string::npos ||
                                      status_l.find("example") != std::string::npos || status_l.find("abandoned") != std::string::npos ||
                                      status_l.find("released") != std::string::npos;
                    const bool skip = is_placeholder_cell(range) || is_separator_cell(range) ||
                                      (starts_with(range, "_") && ends_with(range, "_")) || done || is_header_range_cell(range) ||
                                      (range.find("0x") == std::string::npos && range.find("0X") == std::string::npos);
                    if (!skip) {
                        std::optional<std::string> module_hint = extract_module(range);
                        if (!module_hint && !cells.empty()) {
                            module_hint = extract_module(cells[0]);
                        }
                        if (!module_hint && looks_like_module_cell(cells[0])) {
                            module_hint = cells[0];
                        }
                        bool found = false;
                        std::size_t search_from = 0;
                        while (search_from < range.size()) {
                            if (const auto span = parse_span_from(range, search_from)) {
                                found = true;
                                Claim claim;
                                claim.id = std::nullopt;
                                if (span->module_token) {
                                    claim.module = extract_module(*span->module_token).value_or(module_hint.value_or("arm9"));
                                } else {
                                    claim.module = module_hint.value_or("arm9");
                                }
                                claim.start = span->start;
                                claim.end = span->start + span->size;
                                claim.handle = who;
                                out.push_back(std::move(claim));
                                search_from = std::max(span->next, search_from + 1);
                            } else {
                                ++search_from;
                            }
                        }
                        if (!found) {
                            if (const auto bare = parse_bare_range(range)) {
                                Claim claim;
                                claim.module = module_hint.value_or("arm9");
                                claim.start = bare->first;
                                claim.end = bare->second;
                                claim.handle = who;
                                out.push_back(std::move(claim));
                            }
                        }
                    }
                }
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return out;
}

std::unordered_map<std::string, std::string> merge_locked_map(const std::vector<ChaosFunction>& functions, const std::vector<Claim>& claims) {
    std::unordered_map<std::string, std::string> locked;
    if (claims.empty()) {
        return locked;
    }
    std::unordered_map<std::string, std::vector<const Claim*>> by_module;
    for (const auto& claim : claims) {
        by_module[claim.module].push_back(&claim);
    }
    for (const auto& function : functions) {
        if (function.matched) {
            continue;
        }
        const auto found = by_module.find(function.module);
        if (found == by_module.end()) {
            continue;
        }
        for (const Claim* claim : found->second) {
            if (function.addr < claim->end && function.addr + function.size > claim->start) {
                locked.emplace(function.id, claim->handle.value_or("someone"));
                break;
            }
        }
    }
    return locked;
}

Result<std::pair<std::vector<Claim>, bool>> load_claims(const HttpClient& client, const std::string* claims_api, const std::string* github) {
    std::vector<Claim> collected;
    bool live = false;
    if (claims_api != nullptr && !claims_api->empty()) {
        ClaimsClient api(client, *claims_api);
        auto listed = api.list();
        if (listed.ok()) {
            collected.insert(collected.end(), listed.value().begin(), listed.value().end());
            live = true;
        }
    }
    if (github != nullptr) {
        if (const auto parsed = parse_github(*github)) {
            for (const char* branch : {"main", "master"}) {
                const std::string url = "https://raw.githubusercontent.com/" + parsed->first + "/" + parsed->second + "/" + branch + "/CLAIMS.md";
                auto response = client.get(url);
                if (response.ok() && response.value().ok()) {
                    auto rows = parse_claims_md(response.value().body);
                    collected.insert(collected.end(), rows.begin(), rows.end());
                    live = true;
                    break;
                }
            }
        }
    }
    return std::make_pair(std::move(collected), live);
}

std::filesystem::path chaos_config_home() { return chaos_home_path(); }

}  // namespace chaos
