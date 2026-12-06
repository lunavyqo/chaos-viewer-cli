#include "chaos/prompt.hpp"

#include "chaos/util.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace chaos {
namespace {

std::string head_text(std::string_view text) {
    const std::size_t count = std::min<std::size_t>(text.size(), 400);
    return std::string(text.substr(0, count));
}

std::optional<std::uint32_t> overlay_base_from_yaml(const std::filesystem::path& repo, std::uint32_t id) {
    const char* relatives[] = {"extracted/dsd/arm9_overlays/overlays.yaml", "extracted/dsd/overlays.yaml"};
    for (const char* relative : relatives) {
        auto text = read_text_file(repo / path_from_utf8(relative));
        if (!text.ok()) {
            continue;
        }
        if (const auto base = parse_overlay_base(text.value(), id)) {
            return base;
        }
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> overlay_raw_bin(const std::filesystem::path& repo, std::uint32_t index, std::string_view module) {
    const std::vector<std::string> candidates = {
        "extracted/dsd/arm9_overlays/ov" + format_dec_pad(index, 3) + ".bin",
        "extracted/dsd/arm9_overlays/ov" + format_u64(index) + ".bin",
        "extracted/overlays/overlay_" + format_dec_pad(index, 4) + ".bin",
        "extracted/overlay9_" + format_dec_pad(index, 3) + ".bin",
        "extracted/overlay9_" + format_u64(index) + ".bin",
        "extracted/ov" + format_dec_pad(index, 3) + ".bin",
        "extracted/" + std::string(module) + ".bin",
    };
    for (const auto& relative : candidates) {
        const auto path = repo / path_from_utf8(relative);
        if (std::filesystem::is_regular_file(path)) {
            return path;
        }
    }
    return std::nullopt;
}

void store_le16(std::vector<std::uint8_t>& buffer, std::size_t offset, std::uint16_t value) {
    buffer[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    buffer[offset + 1] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
}

void store_le32(std::vector<std::uint8_t>& buffer, std::size_t offset, std::uint32_t value) {
    buffer[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    buffer[offset + 1] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    buffer[offset + 2] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    buffer[offset + 3] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
}

}  // namespace

std::string prompt_header_with_provenance(const ProjectConfig& project, std::size_t count, const std::string& author, std::string_view session_scope,
                                          std::size_t batch_size, const PromptOptions& options);
std::string prompt_section(const ProjectConfig& project, const ChaosFunction& function, const FunctionDetail* detail, const PromptOptions& options);
std::string prompt_provenance_block(const ChaosFunction& function, const FunctionDetail* detail, const std::string& author,
                                    std::string_view session_scope, std::size_t batch_size, const PromptOptions& options);
std::string prompt_footer_with_provenance(const ProjectConfig& project, std::size_t count, const PromptOptions& options, const std::string& author,
                                          std::string_view session_scope, std::size_t batch_size);

const char* cpp_migrate_phase_label(CppMigratePhase phase) {
    return phase == CppMigratePhase::Phase1SdkNamespaces ? "Phase 1 — SDK namespaces (layout-free)" : "General — runbook-driven class slice";
}

const char* cpp_migrate_phase_str(CppMigratePhase phase) {
    return phase == CppMigratePhase::Phase1SdkNamespaces ? "phase1" : "general";
}

std::optional<CppMigratePhase> parse_cpp_migrate_phase(std::string_view text) {
    const std::string lower = ascii_lower(text);
    if (lower == "1" || lower == "phase1" || lower == "phase-1" || lower == "sdk" || lower == "layout-free" || lower == "layoutfree") {
        return CppMigratePhase::Phase1SdkNamespaces;
    }
    if (lower == "general" || lower == "any" || lower == "0" || lower == "all") {
        return CppMigratePhase::General;
    }
    return std::nullopt;
}

std::string append_quick_addition(std::string body, const PromptOptions& options) {
    if (!options.quick_addition) {
        return body;
    }
    const std::string addition = trim_copy(*options.quick_addition);
    if (addition.empty()) {
        return body;
    }
    if (body.empty() || body.back() != '\n') {
        body.push_back('\n');
    }
    body += "\n======================================================================\nQUICK ADDITION\n======================================================================\n";
    body += addition;
    if (addition.empty() || addition.back() != '\n') {
        body.push_back('\n');
    }
    return body;
}

bool is_ghidra_scaffold_text(std::string_view text) {
    const std::string head = head_text(text);
    return head.find("GHIDRA SCAFFOLD") != std::string::npos || (head.find("Ghidra") != std::string::npos && head.find("decompiler") != std::string::npos) ||
           head.find("/* The decompiler") != std::string::npos;
}

bool is_hexrays_scaffold_text(std::string_view text) {
    const std::string head = head_text(text);
    return head.find("HEXRAYS SCAFFOLD") != std::string::npos || head.find("HEX-RAYS SCAFFOLD") != std::string::npos ||
           head.find("Hex-Rays") != std::string::npos || head.find("hexrays") != std::string::npos;
}

std::optional<std::string> load_decomp_dump_file(const std::filesystem::path& dir, std::uint64_t addr) {
    if (!std::filesystem::is_directory(dir)) {
        return std::nullopt;
    }
    const std::filesystem::path candidates[] = {
        dir / ("0x" + format_hex_pad(addr, 8) + ".c"),
        dir / ("0x" + format_hex(addr) + ".c"),
        dir / (format_hex_pad(addr, 8) + ".c"),
    };
    for (const auto& path : candidates) {
        auto text = read_text_file(path);
        if (!text.ok()) {
            continue;
        }
        const std::string trimmed = trim_copy(text.value());
        if (!trimmed.empty()) {
            return trimmed;
        }
    }
    return std::nullopt;
}

std::optional<std::string> resolve_ghidra_draft(const ChaosFunction& function, const FunctionDetail* detail, const PromptOptions& options) {
    if (!options.include_ghidra_draft) {
        return std::nullopt;
    }
    if (options.ghidra_dir) {
        if (const auto text = load_decomp_dump_file(*options.ghidra_dir, function.addr)) {
            return text;
        }
    }
    if (detail && detail->draft && is_ghidra_scaffold_text(*detail->draft)) {
        return trim_copy(*detail->draft);
    }
    return std::nullopt;
}

std::optional<std::string> resolve_hexrays_draft(const ChaosFunction& function, const PromptOptions& options) {
    if (!options.include_ghidra_draft || !options.hexrays_dir) {
        return std::nullopt;
    }
    return load_decomp_dump_file(*options.hexrays_dir, function.addr);
}

std::optional<std::uint32_t> overlay_index(std::string_view module) {
    std::string lower = ascii_lower(trim_copy(module));
    std::string_view rest = lower;
    if (starts_with(rest, "overlay9_")) {
        rest.remove_prefix(9);
    } else if (starts_with(rest, "overlay_")) {
        rest.remove_prefix(8);
    } else if (starts_with(rest, "ovl")) {
        rest.remove_prefix(3);
    } else if (starts_with(rest, "ov")) {
        rest.remove_prefix(2);
    } else {
        return std::nullopt;
    }
    while (!rest.empty() && rest.front() == '_') {
        rest.remove_prefix(1);
    }
    if (rest.empty()) {
        return std::nullopt;
    }
    try {
        std::size_t used = 0;
        const auto value = std::stoul(std::string(rest), &used, 10);
        if (used != rest.size()) {
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(value);
    } catch (...) {
        return std::nullopt;
    }
}

std::vector<std::string> ida_bin_candidates(std::string_view module) {
    const std::string name = trim_copy(module);
    if (iequals(name, "arm9")) {
        return {"extracted/arm9_dec.bin", "extracted/arm9.bin", "extracted/dsd/arm9/arm9.bin"};
    }
    if (iequals(name, "arm7")) {
        return {"extracted/arm7.bin"};
    }
    if (const auto index = overlay_index(name)) {
        return {
            "extracted/ida/" + name + ".elf",
            "extracted/ida/ov" + format_dec_pad(*index, 3) + ".elf",
            "extracted/dsd/arm9_overlays/ov" + format_dec_pad(*index, 3) + ".elf",
            "extracted/dsd/arm9_overlays/ov" + format_dec_pad(*index, 3) + ".bin",
            "extracted/dsd/arm9_overlays/ov" + format_u64(*index) + ".bin",
            "extracted/overlays/overlay_" + format_dec_pad(*index, 4) + ".bin",
            "extracted/overlay9_" + format_dec_pad(*index, 3) + ".bin",
            "extracted/overlay9_" + format_u64(*index) + ".bin",
            "extracted/ov" + format_dec_pad(*index, 3) + ".bin",
            "extracted/" + name + ".bin",
        };
    }
    return {"extracted/" + name + ".bin", "extracted/" + name + "_dec.bin"};
}

std::optional<std::uint32_t> module_image_base(const std::filesystem::path& repo, std::string_view module) {
    const std::string name = trim_copy(module);
    if (iequals(name, "arm9")) {
        return 0x02004000U;
    }
    if (iequals(name, "arm7")) {
        return 0x02380000U;
    }
    const auto index = overlay_index(name);
    if (!index) {
        return std::nullopt;
    }
    return overlay_base_from_yaml(repo, *index);
}

std::optional<std::uint32_t> parse_overlay_base(std::string_view yaml, std::uint32_t want) {
    std::optional<std::uint32_t> current;
    std::size_t start = 0;
    const std::string text(yaml);
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        std::string trimmed = trim_copy(line);
        while (!trimmed.empty() && trimmed.front() == '-') {
            trimmed.erase(trimmed.begin());
            trimmed = trim_copy(trimmed);
        }
        if (starts_with(trimmed, "id:")) {
            try {
                current = static_cast<std::uint32_t>(std::stoul(trim_copy(trimmed.substr(3))));
            } catch (...) {
                current = std::nullopt;
            }
        } else if (starts_with(trimmed, "base_address:") && current == want) {
            try {
                return static_cast<std::uint32_t>(std::stoul(trim_copy(trimmed.substr(std::string("base_address:").size()))));
            } catch (...) {
                return std::nullopt;
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return std::nullopt;
}

Result<void> write_arm_le_elf(std::span<const std::uint8_t> payload, std::uint32_t base, const std::filesystem::path& dest) {
    constexpr std::size_t header = 52;
    constexpr std::size_t program = 32;
    constexpr std::size_t align = 0x1000;
    std::vector<std::uint8_t> buffer(align + payload.size(), 0);
    buffer[0] = 0x7F;
    buffer[1] = 'E';
    buffer[2] = 'L';
    buffer[3] = 'F';
    buffer[4] = 1;
    buffer[5] = 1;
    buffer[6] = 1;
    store_le16(buffer, 16, 2);
    store_le16(buffer, 18, 40);
    store_le32(buffer, 20, 1);
    store_le32(buffer, 24, base);
    store_le32(buffer, 28, static_cast<std::uint32_t>(header));
    store_le32(buffer, 36, 0x05000000U);
    store_le16(buffer, 40, static_cast<std::uint16_t>(header));
    store_le16(buffer, 42, static_cast<std::uint16_t>(program));
    store_le16(buffer, 44, 1);
    store_le16(buffer, 46, 40);
    store_le32(buffer, header, 1);
    store_le32(buffer, header + 4, static_cast<std::uint32_t>(align));
    store_le32(buffer, header + 8, base);
    store_le32(buffer, header + 12, base);
    store_le32(buffer, header + 16, static_cast<std::uint32_t>(payload.size()));
    store_le32(buffer, header + 20, static_cast<std::uint32_t>(payload.size()));
    store_le32(buffer, header + 24, 5);
    store_le32(buffer, header + 28, static_cast<std::uint32_t>(align));
    if (!payload.empty()) {
        std::memcpy(buffer.data() + align, payload.data(), payload.size());
    }
    return write_binary_file(dest, buffer);
}

std::optional<std::filesystem::path> ensure_overlay_elf(const std::filesystem::path& repo, std::string_view module, std::uint32_t index, std::uint32_t base) {
    const auto source = overlay_raw_bin(repo, index, module);
    if (!source) {
        return std::nullopt;
    }
    const auto dest = repo / path_from_utf8("extracted/ida/" + std::string(module) + ".elf");
    bool stale = true;
    std::error_code error;
    if (std::filesystem::exists(dest, error)) {
        const auto dest_time = std::filesystem::last_write_time(dest, error);
        const auto source_time = std::filesystem::last_write_time(*source, error);
        stale = error || dest_time < source_time;
    }
    if (stale) {
        auto payload = read_binary_file(*source);
        if (!payload.ok()) {
            return std::nullopt;
        }
        auto written = write_arm_le_elf(payload.value(), base, dest);
        if (!written.ok()) {
            return std::nullopt;
        }
    }
    if (!std::filesystem::is_regular_file(dest)) {
        return std::nullopt;
    }
    const auto canonical = std::filesystem::weakly_canonical(dest, error);
    return error ? dest : canonical;
}

std::optional<std::filesystem::path> resolve_ida_bin(const std::filesystem::path& repo, std::string_view module) {
    if (const auto index = overlay_index(module)) {
        if (const auto base = module_image_base(repo, module)) {
            if (const auto elf = ensure_overlay_elf(repo, module, *index, *base)) {
                return elf;
            }
        }
    }
    for (const auto& relative : ida_bin_candidates(module)) {
        const auto path = repo / path_from_utf8(relative);
        if (std::filesystem::is_regular_file(path)) {
            std::error_code error;
            const auto canonical = std::filesystem::weakly_canonical(path, error);
            return error ? path : canonical;
        }
    }
    return std::nullopt;
}

std::optional<NearMissDraft> load_nearmiss_db_tip(const std::filesystem::path& repo, std::string_view module, std::uint64_t addr) {
    auto text = read_text_file(repo / "nearmiss" / "db.jsonl");
    if (!text.ok()) {
        return std::nullopt;
    }
    const std::string want = "0x" + format_hex_pad(addr, 8);
    const std::string want_short = "0x" + format_hex(addr);
    std::size_t start = 0;
    while (start <= text.value().size()) {
        const auto end = text.value().find('\n', start);
        std::string line = trim_copy(text.value().substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (!line.empty() && line.front() != '#') {
            try {
                const auto json = nlohmann::json::parse(line);
                const std::string row_module = json.contains("module") && json.at("module").is_string() ? json.at("module").get<std::string>() : "";
                const std::string row_addr = json.contains("addr") && json.at("addr").is_string() ? json.at("addr").get<std::string>() : "";
                bool addr_ok = iequals(row_addr, want) || iequals(row_addr, want_short);
                if (!addr_ok) {
                    const auto parsed = parse_u64_flexible(row_addr);
                    addr_ok = parsed && *parsed == addr;
                }
                if (row_module == module && addr_ok && json.contains("c_source") && json.at("c_source").is_string()) {
                    const std::string source = trim_copy(json.at("c_source").get<std::string>());
                    if (!source.empty()) {
                        NearMissDraft draft;
                        draft.text = source;
                        draft.source = "nearmiss_db";
                        if (json.contains("divergences") && json.at("divergences").is_number_unsigned()) {
                            draft.draft_div = json.at("divergences").get<std::uint64_t>();
                        } else if (json.contains("divergences") && json.at("divergences").is_number_integer() && json.at("divergences").get<std::int64_t>() >= 0) {
                            draft.draft_div = static_cast<std::uint64_t>(json.at("divergences").get<std::int64_t>());
                        }
                        return draft;
                    }
                }
            } catch (...) {
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return std::nullopt;
}

std::optional<NearMissDraft> resolve_near_miss_draft(const ChaosFunction& function, const FunctionDetail* detail, const PromptOptions& options) {
    if (!options.include_near_miss_draft) {
        return std::nullopt;
    }
    if (detail && detail->draft && !is_ghidra_scaffold_text(*detail->draft)) {
        const std::string trimmed = trim_copy(*detail->draft);
        if (!trimmed.empty()) {
            NearMissDraft draft;
            draft.text = trimmed;
            draft.draft_div = detail->draft_div ? detail->draft_div : function.div;
            draft.source = "details";
            return draft;
        }
    }
    if (options.local_repo) {
        if (auto tip = load_nearmiss_db_tip(*options.local_repo, function.module, function.addr)) {
            if (!tip->draft_div) {
                tip->draft_div = function.div;
            }
            return tip;
        }
    }
    return std::nullopt;
}

std::string operator_github_handle(const PromptOptions& options) {
    if (options.claims_session) {
        const std::string handle = trim_copy(options.claims_session->handle);
        if (!handle.empty()) {
            return handle;
        }
    }
    for (const char* key : {"CLAIMS_HANDLE", "GITHUB_HANDLE"}) {
        if (const auto value = product_env(key)) {
            const std::string trimmed = trim_copy(*value);
            if (!trimmed.empty()) {
                return trimmed;
            }
        }
    }
    if (const auto value = env_var("GITHUB_USER")) {
        const std::string trimmed = trim_copy(*value);
        if (!trimmed.empty()) {
            return trimmed;
        }
    }
    return "YOUR_GITHUB_LOGIN";
}

std::string build_builtin_prompt(const ProjectConfig& project_in, const std::vector<FunctionPrompt>& functions, const PromptOptions& options) {
    const ProjectConfig project =
        ProjectConfig::resolve_for_prompt(project_in, options.local_repo ? &*options.local_repo : nullptr);
    const std::size_t count = functions.empty() ? 1 : functions.size();
    const std::string author = operator_github_handle(options);
    const char* session_scope = count <= 1 ? "focused" : "batch";
    const std::size_t batch_size = count <= 1 ? 1 : count;
    std::vector<std::string> parts;
    parts.push_back(prompt_header_with_provenance(project, count, author, session_scope, batch_size, options));
    for (const auto& item : functions) {
        parts.push_back(prompt_section(project, item.function, item.detail ? &*item.detail : nullptr, options));
        parts.push_back(prompt_provenance_block(item.function, item.detail ? &*item.detail : nullptr, author, session_scope, batch_size, options));
    }
    parts.push_back(prompt_footer_with_provenance(project, count, options, author, session_scope, batch_size));
    return append_quick_addition(join_strings(parts, "\n\n"), options);
}

std::string build_prompt(const ProjectConfig& project, const std::vector<FunctionPrompt>& functions, const PromptOptions& options) {
    return build_builtin_prompt(project, functions, options);
}

std::string build_experimental_prompt(const ProjectConfig& project, const std::vector<FunctionPrompt>& functions, const PromptOptions& options) {
    return build_builtin_prompt(project, functions, options);
}

}  // namespace chaos
