#pragma once

#include "chaos/result.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace chaos {

struct HttpResponse {
    int status = 0;
    std::string body;
    [[nodiscard]] bool ok() const noexcept { return status >= 200 && status < 300; }
};

class HttpClient {
public:
    HttpClient() = default;

    [[nodiscard]] Result<HttpResponse> get(std::string_view url) const;
    [[nodiscard]] Result<HttpResponse> post_json(std::string_view url, std::string_view json_body,
                                                 const std::vector<std::pair<std::string, std::string>>& headers) const;
};

[[nodiscard]] Result<HttpClient> build_client();

}  // namespace chaos
