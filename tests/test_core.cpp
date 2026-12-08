#include "chaos/attempts.hpp"
#include "chaos/claims.hpp"
#include "chaos/conventions.hpp"
#include "chaos/discover.hpp"
#include "chaos/generate.hpp"
#include "chaos/load.hpp"
#include "chaos/modules.hpp"
#include "chaos/projects.hpp"
#include "chaos/schema.hpp"
#include "chaos/templates.hpp"
#include "chaos/tools.hpp"
#include "chaos/util.hpp"

#include "temp_dir.hpp"

#include <doctest/doctest.h>

#include <unordered_set>

TEST_CASE("github parse and source equivalence") {
    const auto parsed = chaos::parse_github("https://github.com/tangosdev/sm64ds-decomp");
    REQUIRE(parsed.has_value());
    CHECK(parsed->first == "tangosdev");
    CHECK(parsed->second == "sm64ds-decomp");
    const auto dotted = chaos::parse_github("https://github.com/tangosdev/sm64ds-decomp.git");
    REQUIRE(dotted.has_value());
    CHECK(dotted->second == "sm64ds-decomp");
    CHECK(chaos::sources_equivalent("https://github.com/You/Demo/", "https://github.com/you/demo"));
}

TEST_CASE("details base keeps a trailing separator") {
    const auto path = chaos::DataSource::from_input("C:/atlas/lagoon-db.json");
    const auto base = chaos::details_base_from_source(path);
    CHECK((base.ends_with("details/") || base.ends_with("details\\")));
    chaos::DataSource url;
    url.kind = chaos::DataSourceKind::Url;
    url.text = "https://raw.githubusercontent.com/o/r/lagoon-data/lagoon-db.json";
    CHECK(chaos::details_base_from_source(url) == "https://raw.githubusercontent.com/o/r/lagoon-data/details/");
}

TEST_CASE("numeric matched flags") {
    const char* text = R"({
      "stats": {"totalFunctions": 2, "matchedFunctions": 1, "totalBytes": 2, "matchedBytes": 1, "moduleCount": 1},
      "functions": [
        {"id": "a", "module": "arm9", "name": "one", "addr": 1, "size": 1, "matched": 1},
        {"id": "b", "module": "arm9", "name": "zero", "addr": 2, "size": 1, "matched": 0}
      ]
    })";
    auto parsed = chaos::parse_lagoon_db_json(text);
    REQUIRE(parsed.ok());
    REQUIRE(parsed.value().functions.size() == 2);
    CHECK(parsed.value().functions[0].matched);
    CHECK_FALSE(parsed.value().functions[1].matched);
}

TEST_CASE("provenance json roundtrip") {
    chaos::MatchProvenance ai;
    ai.kind = chaos::ProvenanceKind::Ai;
    ai.model = "grok-4.5";
    ai.reasoning = "high";
    ai.harness = "grok-build";
    const auto encoded = chaos::match_provenance_to_json(ai);
    auto decoded = chaos::match_provenance_from_json(encoded);
    REQUIRE(decoded.ok());
    CHECK(decoded.value() == ai);
    chaos::MatchProvenance human;
    human.kind = chaos::ProvenanceKind::Human;
    human.by = "ada";
    auto human_decoded = chaos::match_provenance_from_json(chaos::match_provenance_to_json(human));
    REQUIRE(human_decoded.ok());
    CHECK(human_decoded.value().kind == chaos::ProvenanceKind::Human);
    CHECK(human_decoded.value().by == "ada");
}

TEST_CASE("project profiles roundtrip") {
    TempDir dir;
    auto store = chaos::ProjectStore::load_from_home(dir.path);
    chaos::ProjectProfile profile;
    profile.id = "demo";
    profile.name = "Demo";
    profile.source = "https://github.com/you/demo";
    REQUIRE(store.upsert(profile).ok());
    REQUIRE(store.set_active(&profile.id).ok());
    auto loaded = chaos::ProjectStore::load_from_home(dir.path);
    CHECK(loaded.active_id == "demo");
    REQUIRE(loaded.projects.size() == 1);
    CHECK(loaded.projects[0].convention == chaos::Convention::Default);

    const auto legacy = dir.path / "projects.toml";
    REQUIRE(chaos::write_text_file(legacy, "[[projects]]\nid = \"legacy\"\nname = \"Legacy\"\nsource = \"https://github.com/you/legacy\"\n").ok());
    auto missing = chaos::ProjectStore::load_from_home(dir.path);
    REQUIRE(missing.projects.size() == 1);
    CHECK(missing.projects[0].convention == chaos::Convention::Default);
    CHECK_FALSE(missing.projects[0].local_repo.has_value());
    missing.projects[0].convention = chaos::Convention::Experimental;
    missing.projects[0].local_repo = "/tmp/my-decomp";
    REQUIRE(missing.save().ok());
    auto again = chaos::ProjectStore::load_from_home(dir.path);
    CHECK(again.projects[0].convention == chaos::Convention::Experimental);
    CHECK(again.projects[0].local_repo == "/tmp/my-decomp");
    CHECK(chaos::ProjectStore::suggest_id("https://github.com/you/sm64ds-decomp") == "sm64ds-decomp");
    CHECK(chaos::ProjectStore::suggest_id("https://raw.githubusercontent.com/you/electroplankton-decomp/lagoon-data/lagoon-db.json") == "electroplankton-decomp");
    CHECK_FALSE(chaos::sanitize_project_id("bad id").ok());
}

TEST_CASE("corrupt projects file is kept") {
    TempDir dir;
    const auto path = dir.path / "projects.toml";
    const std::string original = "this is not toml [[[";
    REQUIRE(chaos::write_text_file(path, original).ok());
    auto store = chaos::ProjectStore::load_from_home(dir.path);
    CHECK_FALSE(store.load_error.empty());
    chaos::ProjectProfile profile;
    profile.id = "intruder";
    profile.name = "Intruder";
    profile.source = "https://github.com/you/intruder";
    CHECK_FALSE(store.upsert(profile).ok());
    auto body = chaos::read_text_file(path);
    REQUIRE(body.ok());
    CHECK(body.value() == original);
}

#ifdef _WIN32
TEST_CASE("windows cmd editor is launched") {
    TempDir dir;
    const auto script = dir.path / "editor.cmd";
    const auto marker = dir.path / "ran.txt";
    const auto target = dir.path / "note.toml";
    REQUIRE(chaos::write_text_file(target, "x\n").ok());
    REQUIRE(chaos::write_text_file(script, "@echo off\r\necho ok> \"%~dp0ran.txt\"\r\nexit /b 0\r\n").ok());
    const auto old_path = chaos::env_var("PATH");
    const auto old_editor = chaos::env_var("EDITOR");
    const auto old_visual = chaos::env_var("VISUAL");
    chaos::set_env_var("PATH", "C:\\Windows\\System32");
    chaos::set_env_var("VISUAL", chaos::path_to_utf8(script).c_str());
    chaos::unset_env_var("EDITOR");
    const auto opened = chaos::open_in_editor(target);
    if (old_path) {
        chaos::set_env_var("PATH", old_path->c_str());
    }
    if (old_editor) {
        chaos::set_env_var("EDITOR", old_editor->c_str());
    } else {
        chaos::unset_env_var("EDITOR");
    }
    if (old_visual) {
        chaos::set_env_var("VISUAL", old_visual->c_str());
    } else {
        chaos::unset_env_var("VISUAL");
    }
    REQUIRE_MESSAGE(opened.ok(), opened.message());
    CHECK(chaos::read_text_file(marker).ok());
}
#endif

TEST_CASE("claims markdown and locks") {
    const char* sm64 = R"(
| Range | Who | Date | Status |
|-------|-----|------|--------|
| ov002 func_x (0x021019d0, size 0x100) | alice | 2026-07-02 | active |
| ov002 func_y (0x02102000, size 0x80) | bob | 2026-07-02 | done |
)";
    const auto active = chaos::parse_claims_md(sm64);
    REQUIRE(active.size() == 1);
    CHECK(active[0].module == "ov002");
    CHECK(active[0].start == 0x021019d0ULL);
    CHECK(active[0].end == 0x021019d0ULL + 0x100ULL);
    CHECK(active[0].handle == "alice");

    const char* empty = R"(
| Module | Range (inclusive) | Claimant | Date (UTC) | Status | Notes |
|--------|-------------------|----------|------------|--------|-------|
| —      | —                 | —        | —          | —      | empty |
)";
    CHECK(chaos::parse_claims_md(empty).empty());

    const char* electro = R"(
| Module | Range (inclusive) | Claimant | Date (UTC) | Status | Notes |
|--------|-------------------|----------|------------|--------|-------|
| arm9   | 0x02000000-0x02001000 | alice | 2026-07-12 | active | working |
)";
    const auto rows = chaos::parse_claims_md(electro);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].module == "arm9");
    CHECK(rows[0].start == 0x02000000ULL);
    CHECK(rows[0].end == 0x02001000ULL);
    CHECK(rows[0].handle == "alice");

    chaos::ChaosFunction function;
    function.id = "ov002:0x21019d0";
    function.module = "ov002";
    function.name = "func_x";
    function.addr = 0x021019d0ULL;
    function.size = 0x10;
    const auto locked = chaos::merge_locked_map({function}, active);
    CHECK(locked.at(function.id) == "alice");
}

TEST_CASE("lock ownership and module sort") {
    const std::string handle = "lunavyqo";
    CHECK(chaos::lock_is_mine("lunavyqo", &handle));
    CHECK(chaos::lock_is_mine("Lunavyqo/agent", &handle));
    CHECK(chaos::lock_is_mine("lunavyqo (notes)", &handle));
    CHECK(chaos::lock_is_mine("LUNAVYQO (Grok)", &handle));
    CHECK_FALSE(chaos::lock_is_mine("lunavyqo-imposter", &handle));
    std::vector<std::string> modules = {"a", "b", "c"};
    std::vector<std::pair<std::string, chaos::ModuleAgg>> rows = {{"a", {1, 2, 10}}, {"b", {1, 99, 20}}, {"c", {5, 5, 30}}};
    chaos::sort_modules(modules, rows, chaos::ModuleSort::OpenDesc);
    CHECK(modules == std::vector<std::string>{"b", "a", "c"});
    modules = {"a", "b", "c"};
    chaos::sort_modules(modules, rows, chaos::ModuleSort::OpenAsc);
    CHECK(modules == std::vector<std::string>{"c", "a", "b"});
    CHECK(chaos::cycle_module_sort(chaos::ModuleSort::Name) == chaos::ModuleSort::OpenDesc);
    CHECK(chaos::cycle_module_sort(chaos::ModuleSort::OpenDesc) == chaos::ModuleSort::OpenAsc);
    CHECK(chaos::cycle_module_sort(chaos::ModuleSort::OpenAsc) == chaos::ModuleSort::Count);
    CHECK(chaos::cycle_module_sort(chaos::ModuleSort::Count) == chaos::ModuleSort::Bytes);
    CHECK(chaos::cycle_module_sort(chaos::ModuleSort::Bytes) == chaos::ModuleSort::Name);
    CHECK(chaos::contains_ignore_ascii_case("Arm9 Func", "arm9"));
}

TEST_CASE("templates and tool catalog") {
    TempDir dir;
    chaos::set_env_var("LAGOON_HOME", chaos::path_to_utf8(dir.path).c_str());
    auto store = chaos::TemplateStore::load();
    CHECK(store.get(chaos::builtin_template_id) != nullptr);
    CHECK(store.get(chaos::builtin_experimental_id) != nullptr);
    CHECK(store.default_id() == chaos::builtin_template_id);
    CHECK(std::filesystem::exists(dir.path / "templates" / "short.toml"));
    chaos::UserTemplateFile file;
    file.header = "H {n} {project_name}";
    file.function = "F {name} 0x{addrHex} {section_verify}";
    file.footer = "Foot {rules}";
    chaos::ProjectConfig project;
    project.name = "demo";
    project.github = "https://github.com/you/demo";
    project.setup = "clone {github}";
    project.compiler = "cc";
    project.verify_command = "verify {name} 0x{addrHex}";
    project.rules = "no ROM";
    chaos::ChaosFunction function;
    function.id = "arm9:0x1";
    function.module = "arm9";
    function.name = "foo";
    function.addr = 0x100;
    function.size = 16;
    chaos::FunctionPrompt item{function, std::nullopt};
    const auto text = chaos::render_user_template(file, project, {item}, {});
    CHECK(text.find("H 1 demo") != std::string::npos);
    CHECK(text.find("F foo 0x100") != std::string::npos);
    CHECK(text.find("VERIFY:\n  verify foo 0x100") != std::string::npos);
    CHECK(text.find("Foot no ROM") != std::string::npos);
    project.name = "exp-demo";
    const auto experimental = store.render(chaos::builtin_experimental_id, project, {item}, {});
    REQUIRE(experimental.ok());
    CHECK(experimental.value().find("MATCH_RESULT") != std::string::npos);
    CHECK(experimental.value().find("matchProvenance") != std::string::npos);
    const std::string copy_name = "My Copy";
    auto created = store.create_from_builtin("my-copy", &copy_name);
    REQUIRE(created.ok());
    const auto body = chaos::read_text_file(created.value());
    REQUIRE(body.ok());
    CHECK(body.value().find("name = \"My Copy\"") != std::string::npos);
    CHECK(body.value().find("section_disasm") != std::string::npos);
    CHECK_FALSE(chaos::sanitize_template_id("bad id").ok());
    CHECK(chaos::provenance_model_count == 21);
    CHECK(store.provenance_model() == "grok-4.5");
    CHECK(store.provenance_model_label() == "Grok 4.5");
    CHECK(store.provenance_reasoning() == "high");
    CHECK(store.provenance_harness() == "grok-build");
    REQUIRE(store.set_provenance_model("claude-opus-4.8").ok());
    CHECK(store.cycle_provenance_reasoning(1).value() == "medium");
    CHECK(store.cycle_provenance_harness(1).value() == "cursor-agent");
    auto saved = chaos::load_user_config(store.config_path);
    CHECK(saved.provenance_model == "claude-opus-4.8");
    CHECK(saved.provenance_reasoning == "medium");
    CHECK(saved.provenance_harness == "cursor-agent");
    chaos::unset_env_var("LAGOON_HOME");

    CHECK(chaos::tool_cards().size() >= 10);
    std::unordered_set<std::string> names;
    for (const auto& card : chaos::tool_cards()) {
        CHECK(names.insert(card.name).second);
        CHECK(card.summary[0] != '\0');
        CHECK(card.detect0 != nullptr);
    }
    const auto experimental_category = chaos::ToolCategory::Experimental;
    const auto experimental_tools = chaos::filtered_tool_indices(&experimental_category);
    CHECK_FALSE(experimental_tools.empty());
}

TEST_CASE("generate lagoon-db from function and data lists") {
    TempDir dir;
    const auto asm_dir = dir.path / "asm";
    std::filesystem::create_directories(asm_dir / "SLUS");
    std::filesystem::create_directories(asm_dir / "OPEN");
    REQUIRE(chaos::write_text_file(asm_dir / "SLUS" / "functions.txt", "80010000 00000010 func_80010000\n80010010 00000008 entry_80010010\n").ok());
    REQUIRE(chaos::write_text_file(asm_dir / "SLUS" / "data.txt", "80020000 00000008 str_80020000\n").ok());
    REQUIRE(chaos::write_text_file(asm_dir / "OPEN" / "functions.txt", "80080000 0000000C func_80080000\n").ok());
    const auto out = chaos::default_atlas_path(asm_dir);
    CHECK(out.filename() == "lagoon-db.json");
    CHECK(out.parent_path().filename() == "data");

    chaos::GenerateOptions options;
    options.asm_dir = asm_dir;
    options.name = "persona-decomp";
    options.github = "https://github.com/lunavyqo/persona-decomp";
    options.generated_at = "2026-12-08 16:33";
    auto generated = chaos::generate_lagoon_db(options);
    REQUIRE(generated.ok());
    CHECK(generated.value().functions == 3);
    CHECK(generated.value().function_bytes == 0x10 + 0x08 + 0x0C);
    CHECK(generated.value().data == 1);
    CHECK(generated.value().data_bytes == 8);
    CHECK(generated.value().modules == 2);

    auto parsed = chaos::parse_lagoon_db_json(generated.value().json);
    REQUIRE(parsed.ok());
    CHECK(parsed.value().generated_at == "2026-12-08 16:33");
    CHECK(parsed.value().project_name() == "persona-decomp");
    REQUIRE(parsed.value().functions.size() == 3);
    CHECK(parsed.value().functions[0].id == "OPEN:0x80080000");
    CHECK(parsed.value().functions[1].id == "SLUS:0x80010000");
    CHECK(parsed.value().functions[1].name == "func_80010000");
    CHECK(parsed.value().functions[1].size == 16);
    CHECK_FALSE(parsed.value().functions[1].matched);
    REQUIRE(parsed.value().data.size() == 1);
    CHECK(parsed.value().data[0].name == "str_80020000");
    CHECK(parsed.value().data[0].floor == "data");
    CHECK(parsed.value().stats.total_functions == 3);
    CHECK(parsed.value().stats.module_count == 2);

    REQUIRE(chaos::write_text_file(asm_dir / "OPEN" / "data.txt", "not a symbol\n").ok());
    auto rejected = chaos::generate_lagoon_db(options);
    CHECK_FALSE(rejected.ok());
}
