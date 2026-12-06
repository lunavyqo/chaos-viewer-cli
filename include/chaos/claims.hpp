#pragma once

#include "chaos/http.hpp"
#include "chaos/result.hpp"
#include "chaos/schema.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace chaos {

struct Claim {
    std::optional<std::string> id;
    std::string module;
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    std::optional<std::string> handle;
    std::optional<std::string> note;
};

struct ClaimsSession {
    std::string token;
    std::string handle;

    [[nodiscard]] static std::optional<ClaimsSession> from_env();
    [[nodiscard]] static std::optional<ClaimsSession> load();
    [[nodiscard]] bool ready() const;
};

struct MyClaimRecord {
    std::string id;
    std::string module;
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    std::string name;
    bool operator==(const MyClaimRecord& other) const {
        return id == other.id && module == other.module && start == other.start && end == other.end && name == other.name;
    }
};

struct SavedClaimsAuth {
    std::string token;
    std::string handle;
    std::optional<std::string> api;
    std::vector<MyClaimRecord> my_claims;
};

struct WriteResponse {
    std::optional<bool> ok;
    std::optional<std::string> error;
    std::optional<Claim> claim;
    std::string raw;
};

[[nodiscard]] std::string normalize_claims_api_base(std::string_view api);
[[nodiscard]] std::optional<SavedClaimsAuth> load_saved_auth();
[[nodiscard]] Result<void> save_auth(const ClaimsSession& session, const std::string* api, const std::vector<MyClaimRecord>& my_claims);
[[nodiscard]] Result<void> clear_saved_auth();
[[nodiscard]] std::vector<MyClaimRecord> load_my_claims();
[[nodiscard]] Result<void> open_in_browser(std::string_view url);
[[nodiscard]] std::vector<Claim> parse_claims_md(std::string_view text);
[[nodiscard]] std::unordered_map<std::string, std::string> merge_locked_map(const std::vector<ChaosFunction>& functions, const std::vector<Claim>& claims);

class ClaimsClient {
public:
    ClaimsClient(HttpClient client, std::string claims_api);

    [[nodiscard]] std::string origin() const;
    [[nodiscard]] Result<std::vector<Claim>> list() const;
    [[nodiscard]] Result<std::string> instructions() const;
    [[nodiscard]] Result<WriteResponse> try_lock(const ClaimsSession& session, std::string_view module, std::uint64_t start, std::uint64_t end,
                                                 const std::string* note) const;
    [[nodiscard]] Result<WriteResponse> renew(const ClaimsSession& session, std::string_view claim_id) const;
    [[nodiscard]] Result<WriteResponse> release(const ClaimsSession& session, std::string_view claim_id) const;
    [[nodiscard]] Result<ClaimsSession> exchange_github_token(std::string_view access_token) const;

    std::string base;
    HttpClient client;
};

[[nodiscard]] Result<ClaimsSession> session_from_gh_cli(const ClaimsClient& client);
[[nodiscard]] Result<std::pair<std::vector<Claim>, bool>> load_claims(const HttpClient& client, const std::string* claims_api,
                                                                      const std::string* github);

}  // namespace chaos
