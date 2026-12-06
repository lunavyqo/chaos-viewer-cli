#include "chaos/http.hpp"

#include "chaos/util.hpp"

#include <cctype>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#ifndef WINHTTP_OPTION_DECOMPRESSION
#define WINHTTP_OPTION_DECOMPRESSION 118
#endif
#ifndef WINHTTP_DECOMPRESSION_FLAG_GZIP
#define WINHTTP_DECOMPRESSION_FLAG_GZIP 0x00000001
#endif
#ifndef WINHTTP_DECOMPRESSION_FLAG_DEFLATE
#define WINHTTP_DECOMPRESSION_FLAG_DEFLATE 0x00000002
#endif
#ifndef WINHTTP_DECOMPRESSION_FLAG_ALL
#define WINHTTP_DECOMPRESSION_FLAG_ALL (WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE)
#endif
#else
#include <curl/curl.h>
#endif

namespace chaos {
namespace {

#ifdef _WIN32
std::wstring utf8_to_wide(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), needed);
    return wide;
}

struct WinHttpHandle {
    HINTERNET value = nullptr;
    explicit WinHttpHandle(HINTERNET handle) : value(handle) {}
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    ~WinHttpHandle() {
        if (value != nullptr) {
            WinHttpCloseHandle(value);
        }
    }
};

Result<HttpResponse> winhttp_request(std::string_view method, std::string_view url, std::string_view body,
                                     const std::vector<std::pair<std::string, std::string>>& headers) {
    const std::wstring wide_url = utf8_to_wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    std::wstring host(wide_url.size() + 1, L'\0');
    std::wstring path(wide_url.size() + 8, L'\0');
    std::wstring extra(wide_url.size() + 8, L'\0');
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    parts.lpszExtraInfo = extra.data();
    parts.dwExtraInfoLength = static_cast<DWORD>(extra.size());
    if (WinHttpCrackUrl(wide_url.c_str(), 0, 0, &parts) == FALSE) {
        return Result<HttpResponse>::failure(std::string("GET ") + std::string(url) + ": bad url");
    }
    host.resize(parts.dwHostNameLength);
    path.resize(parts.dwUrlPathLength);
    extra.resize(parts.dwExtraInfoLength);
    const std::wstring target = path + extra;

    WinHttpHandle session(WinHttpOpen(L"chaos-viewer-cli/0.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0));
    if (session.value == nullptr) {
        return Result<HttpResponse>::failure(std::string("GET ") + std::string(url) + ": timeout opening session");
    }
    WinHttpSetTimeouts(session.value, 10000, 10000, 60000, 60000);
    WinHttpHandle connection(WinHttpConnect(session.value, host.c_str(), parts.nPort, 0));
    if (connection.value == nullptr) {
        return Result<HttpResponse>::failure(std::string("GET ") + std::string(url) + ": timeout connecting");
    }
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    const std::wstring wide_method = utf8_to_wide(method);
    WinHttpHandle request(WinHttpOpenRequest(connection.value, wide_method.c_str(), target.c_str(), nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (request.value == nullptr) {
        return Result<HttpResponse>::failure(std::string("GET ") + std::string(url));
    }
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(request.value, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));
    std::wstring header_block = L"Accept-Encoding: gzip\r\n";
    for (const auto& header : headers) {
        header_block += utf8_to_wide(header.first);
        header_block += L": ";
        header_block += utf8_to_wide(header.second);
        header_block += L"\r\n";
    }
    const BOOL sent = WinHttpSendRequest(request.value, header_block.c_str(), static_cast<DWORD>(header_block.size()),
                                         body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
                                         static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
    if (sent == FALSE) {
        const DWORD code = GetLastError();
        const char* hint = code == ERROR_WINHTTP_TIMEOUT ? "timed out" : "error sending request";
        return Result<HttpResponse>::failure(std::string("GET ") + std::string(url) + ": " + hint);
    }
    if (WinHttpReceiveResponse(request.value, nullptr) == FALSE) {
        const DWORD code = GetLastError();
        const char* hint = code == ERROR_WINHTTP_TIMEOUT ? "timed out" : "error sending request";
        return Result<HttpResponse>::failure(std::string("GET ") + std::string(url) + ": " + hint);
    }
    DWORD status = 0;
    DWORD status_size = sizeof(status);
    WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                        &status_size, WINHTTP_NO_HEADER_INDEX);
    HttpResponse response;
    response.status = static_cast<int>(status);
    while (true) {
        DWORD available = 0;
        if (WinHttpQueryDataAvailable(request.value, &available) == FALSE) {
            break;
        }
        if (available == 0) {
            break;
        }
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (WinHttpReadData(request.value, chunk.data(), available, &read) == FALSE) {
            break;
        }
        chunk.resize(read);
        response.body += chunk;
    }
    return response;
}
#else
std::size_t curl_write(char* data, std::size_t size, std::size_t count, void* user) {
    auto* out = static_cast<std::string*>(user);
    out->append(data, size * count);
    return size * count;
}

Result<HttpResponse> curl_request(std::string_view method, std::string_view url, std::string_view body,
                                  const std::vector<std::pair<std::string, std::string>>& headers) {
    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        return Result<HttpResponse>::failure("build HTTP client");
    }
    HttpResponse response;
    const std::string url_string(url);
    const std::string method_string(method);
    curl_easy_setopt(curl, CURLOPT_URL, url_string.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "chaos-viewer-cli/0.1");
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method_string.c_str());
    curl_slist* header_list = nullptr;
    for (const auto& header : headers) {
        header_list = curl_slist_append(header_list, (header.first + ": " + header.second).c_str());
    }
    if (!body.empty()) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    }
    if (header_list != nullptr) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
    }
    const CURLcode code = curl_easy_perform(curl);
    if (code != CURLE_OK) {
        const std::string message = curl_easy_strerror(code);
        curl_slist_free_all(header_list);
        curl_easy_cleanup(curl);
        const bool timeout = code == CURLE_OPERATION_TIMEDOUT || code == CURLE_COULDNT_CONNECT;
        return Result<HttpResponse>::failure(std::string("GET ") + url_string + ": " +
                                             (timeout ? "timed out " : "error sending request ") + message);
    }
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    response.status = static_cast<int>(status);
    curl_slist_free_all(header_list);
    curl_easy_cleanup(curl);
    return response;
}
#endif

}  // namespace

Result<HttpClient> build_client() { return HttpClient{}; }

Result<HttpResponse> HttpClient::get(std::string_view url) const {
#ifdef _WIN32
    return winhttp_request("GET", url, {}, {});
#else
    return curl_request("GET", url, {}, {});
#endif
}

Result<HttpResponse> HttpClient::post_json(std::string_view url, std::string_view json_body,
                                           const std::vector<std::pair<std::string, std::string>>& headers) const {
    auto all = headers;
    bool has_type = false;
    for (const auto& header : all) {
        if (iequals(header.first, "Content-Type")) {
            has_type = true;
        }
    }
    if (!has_type) {
        all.emplace_back("Content-Type", "application/json");
    }
#ifdef _WIN32
    return winhttp_request("POST", url, json_body, all);
#else
    return curl_request("POST", url, json_body, all);
#endif
}

}  // namespace chaos
