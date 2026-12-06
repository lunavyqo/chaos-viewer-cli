#include "chaos/langmode.hpp"

#include "chaos/util.hpp"

#include <algorithm>

namespace chaos {

std::optional<std::string> symbol_from_src_path(std::string_view relative) {
    const auto path = path_from_utf8(relative);
    const std::string stem = path.stem().string();
    if (starts_with(stem, "_Z")) {
        return stem;
    }
    return std::nullopt;
}

Result<std::vector<LangmodeFile>> list_langmode_files(const std::filesystem::path& local_repo, std::string_view which) {
    const auto script = local_repo / "tools" / "langmode_audit.py";
    if (!std::filesystem::is_regular_file(script)) {
        return Result<std::vector<LangmodeFile>>::failure("no tools/langmode_audit.py under " + path_to_utf8(local_repo) +
                                                          " — Phase 1 list needs a sm64ds-shaped decomp");
    }
    const auto output = run_command(path_from_utf8("python3"), {path_to_utf8(script), "--list", std::string(which)}, &local_repo, false);
    if (!output.ok()) {
        return Result<std::vector<LangmodeFile>>::failure("langmode_audit.py --list " + std::string(which) + " failed: " + output.err);
    }
    std::vector<LangmodeFile> rows;
    std::size_t start = 0;
    while (start <= output.out.size()) {
        const auto end = output.out.find('\n', start);
        auto line = output.out.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        line = trim_copy(line);
        if (!line.empty() && line.front() != '#') {
            LangmodeFile row;
            row.rel_path = line;
            if (const auto symbol = symbol_from_src_path(line)) {
                row.symbol = *symbol;
            } else {
                row.symbol = path_from_utf8(line).stem().string();
                if (row.symbol.empty()) {
                    row.symbol = line;
                }
            }
            rows.push_back(std::move(row));
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    std::sort(rows.begin(), rows.end(), [](const LangmodeFile& lhs, const LangmodeFile& rhs) { return lhs.rel_path < rhs.rel_path; });
    return rows;
}

Result<std::vector<LangmodeFile>> list_phase1_layout_free(const std::filesystem::path& local_repo) {
    return list_langmode_files(local_repo, "layout-free");
}

Result<std::unordered_set<std::string>> phase1_symbol_set(const std::filesystem::path& local_repo) {
    auto rows = list_phase1_layout_free(local_repo);
    if (!rows.ok()) {
        return Result<std::unordered_set<std::string>>::failure(rows.message());
    }
    std::unordered_set<std::string> symbols;
    for (const auto& row : rows.value()) {
        symbols.insert(row.symbol);
    }
    return symbols;
}

std::optional<std::string> read_src(const std::filesystem::path& local_repo, std::string_view relative) {
    auto text = read_text_file(local_repo / path_from_utf8(relative));
    if (!text.ok()) {
        return std::nullopt;
    }
    return trim_end_copy(text.value());
}

std::filesystem::path abs_src(const std::filesystem::path& local_repo, std::string_view relative) {
    return local_repo / path_from_utf8(relative);
}

}  // namespace chaos
