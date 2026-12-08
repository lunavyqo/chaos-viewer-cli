#include "chaos/generate.hpp"

#include "chaos/util.hpp"

#include <nlohmann/json.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <charconv>
#include <iterator>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace chaos {
namespace {

struct Symbol {
    std::string module;
    std::string name;
    std::uint64_t address = 0;
    std::uint64_t size = 0;
};

std::string timestamp_now() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &time);
#else
    localtime_r(&time, &local);
#endif
    char buffer[32];
    if (std::strftime(buffer, sizeof buffer, "%Y-%m-%d %H:%M", &local) == 0) {
        return "1970-01-01 00:00";
    }
    return buffer;
}

std::filesystem::path absolute_or_original(const std::filesystem::path& path) {
    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error);
    if (error) {
        return path;
    }
    return absolute;
}

std::string derive_name(const std::filesystem::path& asm_dir) {
    const auto path = absolute_or_original(asm_dir);
    if (path.filename() == "asm") {
        const auto parent = path.parent_path().filename();
        if (!parent.empty()) {
            return path_to_utf8(parent);
        }
    }
    const auto name = path.filename();
    if (name.empty()) {
        return "decomp";
    }
    return path_to_utf8(name);
}

std::string hex_address(std::uint64_t value) {
    return fmt::format("{:08X}", value);
}

std::optional<std::uint64_t> parse_hex(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value, 16);
    if (result.ec != std::errc{} || result.ptr != last) {
        return std::nullopt;
    }
    return value;
}

std::vector<std::string> split_tokens(const std::string& line) {
    std::vector<std::string> tokens;
    std::string current;
    for (const char ch : line) {
        if (ch == ' ' || ch == '\t') {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
            continue;
        }
        current.push_back(ch);
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

Result<std::vector<Symbol>> read_symbol_file(const std::filesystem::path& file, const std::string& module) {
    auto text = read_text_file(file);
    if (!text) {
        return Result<std::vector<Symbol>>::failure(text.message());
    }
    std::vector<Symbol> symbols;
    std::uint64_t line_number = 0;
    std::string line;
    const std::string& body = text.value();
    for (std::size_t index = 0; index <= body.size(); ++index) {
        const bool end = index == body.size();
        const char ch = end ? '\n' : body[index];
        if (ch != '\n') {
            if (ch != '\r') {
                line.push_back(ch);
            }
            continue;
        }
        ++line_number;
        const auto tokens = split_tokens(line);
        line.clear();
        if (tokens.empty()) {
            continue;
        }
        if (tokens.size() != 3) {
            return Result<std::vector<Symbol>>::failure(path_to_utf8(file) + ":" + std::to_string(line_number) +
                                                        " expected address, size, and name");
        }
        const auto address = parse_hex(tokens[0]);
        const auto size = parse_hex(tokens[1]);
        if (!address || !size) {
            return Result<std::vector<Symbol>>::failure(path_to_utf8(file) + ":" + std::to_string(line_number) +
                                                        " address and size must be hexadecimal");
        }
        if (*size == 0) {
            return Result<std::vector<Symbol>>::failure(path_to_utf8(file) + ":" + std::to_string(line_number) + " size is zero");
        }
        Symbol symbol;
        symbol.module = module;
        symbol.name = tokens[2];
        symbol.address = *address;
        symbol.size = *size;
        symbols.push_back(std::move(symbol));
    }
    return symbols;
}

void sort_symbols(std::vector<Symbol>& symbols) {
    std::sort(symbols.begin(), symbols.end(), [](const Symbol& left, const Symbol& right) {
        if (left.module != right.module) {
            return left.module < right.module;
        }
        if (left.address != right.address) {
            return left.address < right.address;
        }
        return left.name < right.name;
    });
}

Result<void> reject_duplicates(const std::vector<Symbol>& symbols, const char* kind) {
    std::set<std::pair<std::string, std::uint64_t>> seen;
    for (const auto& symbol : symbols) {
        const auto inserted = seen.emplace(symbol.module, symbol.address);
        if (!inserted.second) {
            return Result<void>::failure(std::string(kind) + " " + symbol.module + " lists 0x" + hex_address(symbol.address) +
                                         " twice");
        }
    }
    return Result<void>::success();
}

nlohmann::ordered_json symbol_json(const Symbol& symbol, bool data) {
    nlohmann::ordered_json json = nlohmann::ordered_json::object();
    json["id"] = symbol.module + ":0x" + hex_address(symbol.address);
    json["module"] = symbol.module;
    json["name"] = symbol.name;
    json["addr"] = symbol.address;
    json["size"] = symbol.size;
    if (data) {
        json["floor"] = "data";
    } else {
        json["matched"] = false;
    }
    return json;
}

std::uint64_t sum_sizes(const std::vector<Symbol>& symbols) {
    std::uint64_t total = 0;
    for (const auto& symbol : symbols) {
        total += symbol.size;
    }
    return total;
}

Result<void> collect_file(const std::filesystem::path& file, std::vector<Symbol>& functions, std::vector<Symbol>& data) {
    const auto filename = file.filename();
    const bool is_functions = filename == "functions.txt";
    const bool is_data = filename == "data.txt";
    if (!is_functions && !is_data) {
        return Result<void>::success();
    }
    const auto module = path_to_utf8(file.parent_path().filename());
    if (module.empty() || module == "." || module == "..") {
        return Result<void>::failure(path_to_utf8(file) + " has no module directory");
    }
    auto symbols = read_symbol_file(file, module);
    if (!symbols) {
        return Result<void>::failure(symbols.message());
    }
    auto& destination = is_functions ? functions : data;
    destination.insert(destination.end(), std::make_move_iterator(symbols.value().begin()), std::make_move_iterator(symbols.value().end()));
    return Result<void>::success();
}

Result<void> collect_tree(const std::filesystem::path& root, std::vector<Symbol>& functions, std::vector<Symbol>& data) {
    std::error_code error;
    if (std::filesystem::is_regular_file(root, error)) {
        return collect_file(root, functions, data);
    }
    if (error || !std::filesystem::is_directory(root, error)) {
        return Result<void>::failure(path_to_utf8(root) + " is not a directory");
    }
    std::filesystem::recursive_directory_iterator iterator(root, std::filesystem::directory_options::skip_permission_denied, error);
    if (error) {
        return Result<void>::failure("cannot read " + path_to_utf8(root));
    }
    const std::filesystem::recursive_directory_iterator end;
    for (; iterator != end; iterator.increment(error)) {
        if (error) {
            return Result<void>::failure("cannot read " + path_to_utf8(root));
        }
        std::error_code status_error;
        if (iterator->is_directory(status_error) && !status_error && iterator->path().filename() == ".git") {
            iterator.disable_recursion_pending();
            continue;
        }
        if (status_error || !iterator->is_regular_file(status_error) || status_error) {
            continue;
        }
        auto collected = collect_file(iterator->path(), functions, data);
        if (!collected) {
            return collected;
        }
    }
    return Result<void>::success();
}

}  // namespace

std::filesystem::path default_atlas_path(const std::filesystem::path& asm_dir) {
    const auto path = absolute_or_original(asm_dir);
    if (path.filename() == "asm") {
        return path.parent_path() / "data" / "lagoon-db.json";
    }
    return path / "lagoon-db.json";
}

Result<GeneratedAtlas> generate_lagoon_db(const GenerateOptions& options) {
    std::vector<Symbol> functions;
    std::vector<Symbol> data;
    auto collected = collect_tree(options.asm_dir, functions, data);
    if (!collected) {
        return Result<GeneratedAtlas>::failure(collected.message());
    }
    if (functions.empty() && data.empty()) {
        return Result<GeneratedAtlas>::failure("no functions.txt or data.txt under " + path_to_utf8(options.asm_dir));
    }
    sort_symbols(functions);
    sort_symbols(data);
    auto unique_functions = reject_duplicates(functions, "functions");
    if (!unique_functions) {
        return Result<GeneratedAtlas>::failure(unique_functions.message());
    }
    auto unique_data = reject_duplicates(data, "data");
    if (!unique_data) {
        return Result<GeneratedAtlas>::failure(unique_data.message());
    }

    std::set<std::string> modules;
    for (const auto& symbol : functions) {
        modules.insert(symbol.module);
    }
    for (const auto& symbol : data) {
        modules.insert(symbol.module);
    }

    const auto function_bytes = sum_sizes(functions);
    const auto data_bytes = sum_sizes(data);
    const std::string name = options.name.empty() ? derive_name(options.asm_dir) : options.name;
    const std::string generated_at = options.generated_at.empty() ? timestamp_now() : options.generated_at;

    nlohmann::ordered_json root = nlohmann::ordered_json::object();
    root["generatedAt"] = generated_at;
    nlohmann::ordered_json project = nlohmann::ordered_json::object();
    project["name"] = name;
    if (!options.github.empty()) {
        project["github"] = options.github;
    }
    if (options.read_first && !options.read_first->empty()) {
        project["readFirst"] = *options.read_first;
    }
    if (options.rules && !options.rules->empty()) {
        project["rules"] = *options.rules;
    }
    if (options.verify_command && !options.verify_command->empty()) {
        project["verifyCommand"] = *options.verify_command;
    }
    root["project"] = std::move(project);

    nlohmann::ordered_json stats = nlohmann::ordered_json::object();
    stats["totalFunctions"] = static_cast<std::uint64_t>(functions.size());
    stats["matchedFunctions"] = 0;
    stats["totalBytes"] = function_bytes;
    stats["matchedBytes"] = 0;
    stats["moduleCount"] = static_cast<std::uint64_t>(modules.size());
    stats["dataSymbols"] = static_cast<std::uint64_t>(data.size());
    stats["dataBytes"] = data_bytes;
    root["stats"] = std::move(stats);

    nlohmann::ordered_json function_rows = nlohmann::ordered_json::array();
    for (const auto& symbol : functions) {
        function_rows.push_back(symbol_json(symbol, false));
    }
    root["functions"] = std::move(function_rows);

    nlohmann::ordered_json data_rows = nlohmann::ordered_json::array();
    for (const auto& symbol : data) {
        data_rows.push_back(symbol_json(symbol, true));
    }
    root["data"] = std::move(data_rows);

    GeneratedAtlas atlas;
    atlas.json = root.dump(2);
    atlas.json.push_back('\n');
    atlas.functions = static_cast<std::uint64_t>(functions.size());
    atlas.function_bytes = function_bytes;
    atlas.data = static_cast<std::uint64_t>(data.size());
    atlas.data_bytes = data_bytes;
    atlas.modules = static_cast<std::uint64_t>(modules.size());
    return atlas;
}

}  // namespace chaos
