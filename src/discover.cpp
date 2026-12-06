#include "chaos/discover.hpp"

#include "chaos/util.hpp"

#include <cctype>

namespace chaos {
namespace {

std::optional<std::pair<std::string, std::string>> parse_raw_github(std::string_view url) {
    const std::string trimmed = trim_copy(url);
    std::string_view rest = trimmed;
    constexpr std::string_view https = "https://raw.githubusercontent.com/";
    constexpr std::string_view http = "http://raw.githubusercontent.com/";
    if (starts_with(rest, https)) {
        rest.remove_prefix(https.size());
    } else if (starts_with(rest, http)) {
        rest.remove_prefix(http.size());
    } else {
        return std::nullopt;
    }
    const auto slash = rest.find('/');
    if (slash == std::string_view::npos) {
        return std::nullopt;
    }
    const auto owner = std::string(rest.substr(0, slash));
    rest.remove_prefix(slash + 1);
    const auto next = rest.find('/');
    const auto name = std::string(next == std::string_view::npos ? rest : rest.substr(0, next));
    if (owner.empty() || name.empty()) {
        return std::nullopt;
    }
    return std::make_pair(owner, name);
}

}  // namespace

std::optional<std::pair<std::string, std::string>> parse_github(std::string_view github) {
    std::string text = trim_copy(github);
    while (!text.empty() && text.back() == '/') {
        text.pop_back();
    }
    const auto index = text.find("github.com/");
    if (index == std::string::npos) {
        return std::nullopt;
    }
    std::string rest = text.substr(index + std::string("github.com/").size());
    std::string owner;
    std::string name;
    std::size_t part = 0;
    std::size_t start = 0;
    while (start <= rest.size() && part < 2) {
        const auto slash = rest.find('/', start);
        auto token = rest.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!token.empty()) {
            if (part == 0) {
                owner = token;
            } else {
                if (ends_with(token, ".git")) {
                    token.resize(token.size() - 4);
                }
                name = token;
            }
            ++part;
        }
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    if (owner.empty() || name.empty()) {
        return std::nullopt;
    }
    return std::make_pair(owner, name);
}

bool sources_equivalent(std::string_view lhs_in, std::string_view rhs_in) {
    auto trim_slash = [](std::string_view text) {
        std::string out = trim_copy(text);
        while (!out.empty() && out.back() == '/') {
            out.pop_back();
        }
        return out;
    };
    const std::string lhs = trim_slash(lhs_in);
    const std::string rhs = trim_slash(rhs_in);
    if (iequals(lhs, rhs)) {
        return true;
    }
    const auto left = parse_github(lhs);
    const auto right = parse_github(rhs);
    if (left && right && iequals(left->first, right->first) && iequals(left->second, right->second)) {
        return true;
    }
    const auto raw_left = parse_raw_github(lhs);
    const auto raw_right = parse_raw_github(rhs);
    return raw_left && raw_right && iequals(raw_left->first, raw_right->first) && iequals(raw_left->second, raw_right->second);
}

Result<ChaosDb> try_load_atlas(const HttpClient& client, std::string_view url) {
    auto response = client.get(url);
    if (!response.ok()) {
        return Result<ChaosDb>::failure(response.message());
    }
    if (!response.value().ok()) {
        return Result<ChaosDb>::failure("HTTP " + std::to_string(response.value().status) + " for " + std::string(url));
    }
    auto db = parse_lagoon_db_json(response.value().body);
    if (!db.ok()) {
        return Result<ChaosDb>::failure("parse lagoon-db.json");
    }
    if (db.value().stats.total_functions > 0 || !db.value().functions.empty()) {
        return std::move(db.value());
    }
    const auto& text = response.value().body;
    if (text.find("\"functions\"") != std::string::npos && text.find("\"stats\"") != std::string::npos) {
        return std::move(db.value());
    }
    return Result<ChaosDb>::failure("empty or invalid atlas at " + std::string(url));
}

Result<std::pair<std::string, ChaosDb>> discover_lagoon_db(const HttpClient& client, std::string_view github, const std::string* branch) {
    const auto parsed = parse_github(github);
    if (!parsed) {
        return Result<std::pair<std::string, ChaosDb>>::failure("not a github.com repo URL: " + std::string(github));
    }
    const auto& owner = parsed->first;
    const auto& name = parsed->second;
    std::vector<std::string> candidates;
    if (branch != nullptr) {
        std::string cleaned = trim_copy(*branch);
        while (!cleaned.empty() && cleaned.front() == '/') {
            cleaned.erase(cleaned.begin());
        }
        while (!cleaned.empty() && cleaned.back() == '/') {
            cleaned.pop_back();
        }
        if (!cleaned.empty()) {
            candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/" + cleaned + "/lagoon-db.json");
            candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/" + cleaned + "/data/lagoon-db.json");
        }
    }
    candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/lagoon-data/lagoon-db.json");
    candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/lagoon-data/data/lagoon-db.json");
    candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/main/data/lagoon-db.json");
    candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/main/lagoon-db.json");
    candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/master/data/lagoon-db.json");
    candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/master/lagoon-db.json");
    candidates.push_back("https://raw.githubusercontent.com/" + owner + "/" + name + "/main/docs/lagoon-db.json");
    candidates.push_back("https://" + owner + ".github.io/" + name + "/data/lagoon-db.json");
    candidates.push_back("https://" + owner + ".github.io/" + name + "/lagoon-db.json");

    std::optional<std::string> last_error;
    bool saw_timeout = false;
    for (const auto& url : candidates) {
        auto loaded = try_load_atlas(client, url);
        if (loaded.ok()) {
            return std::make_pair(url, std::move(loaded.value()));
        }
        const std::string message = url + ": " + loaded.message();
        const auto lower = ascii_lower(message);
        if (lower.find("timed out") != std::string::npos || lower.find("timeout") != std::string::npos ||
            lower.find("error sending request") != std::string::npos) {
            saw_timeout = true;
            last_error = message;
        } else if (!last_error) {
            last_error = message;
        }
    }
    if (saw_timeout) {
        return Result<std::pair<std::string, ChaosDb>>::failure(
            "could not load lagoon-db.json for " + std::string(github) + ": network timed out. Last error: " + last_error.value_or("unknown"));
    }
    return Result<std::pair<std::string, ChaosDb>>::failure(
        "no published lagoon-db.json found for " + std::string(github) +
        " (tried lagoon-data, main, master, pages). Last probe: " + last_error.value_or("no details"));
}

Result<std::string> discover_data_url(const HttpClient& client, std::string_view github, const std::string* branch) {
    auto found = discover_lagoon_db(client, github, branch);
    if (!found.ok()) {
        return Result<std::string>::failure(found.message());
    }
    return found.value().first;
}

}  // namespace chaos
