#include "chaos/launch.hpp"
#include "chaos/util.hpp"

#include "temp_dir.hpp"

#include <doctest/doctest.h>

TEST_CASE("agent command lines") {
    CHECK(chaos::parse_grok_launch_mode("run") == chaos::GrokLaunchMode::Run);
    CHECK(chaos::parse_grok_launch_mode("interactive") == chaos::GrokLaunchMode::Interactive);
    CHECK(chaos::parse_agent_kind("grok") == chaos::AgentKind::Grok);
    CHECK(chaos::parse_agent_kind("codex") == chaos::AgentKind::Codex);
    CHECK(chaos::parse_agent_kind("claude-code") == chaos::AgentKind::Claude);
    CHECK(chaos::parse_agent_kind("agy") == chaos::AgentKind::Antigravity);
    CHECK(chaos::parse_agent_kind("cursor-agent") == chaos::AgentKind::Cursor);
    CHECK(chaos::parse_agent_kind("opencode") == chaos::AgentKind::OpenCode);

    const auto repo = chaos::path_from_utf8("/tmp/my-decomp");
    const auto preamble = chaos::with_repo_preamble("BODY", &repo);
    CHECK(preamble.find("LOCAL DECOMP REPOSITORY") != std::string::npos);
    CHECK(preamble.find("my-decomp") != std::string::npos);
    CHECK(preamble.find("BODY") != std::string::npos);

    const auto bin = chaos::path_from_utf8("/usr/bin/grok");
    const auto prompt = chaos::path_from_utf8("/tmp/p.md");
    const auto cwd = chaos::path_from_utf8("/repo");
    const auto run = chaos::grok_shell_command(bin, chaos::GrokLaunchMode::Run, prompt, &cwd, {});
    CHECK(run.find("cd '/repo'") != std::string::npos);
    CHECK(run.find("--prompt-file") != std::string::npos);
    CHECK(run.find("/tmp/p.md") != std::string::npos);
    CHECK(run.find("--cwd") != std::string::npos);
    CHECK(run.find("press return to close") != std::string::npos);
    CHECK(run.find("exec ") == std::string::npos);

    const auto interactive = chaos::grok_shell_command(bin, chaos::GrokLaunchMode::Interactive, prompt, &cwd, {});
    CHECK(interactive.find("cd '/repo'") != std::string::npos);
    CHECK(interactive.find("--fullscreen") != std::string::npos);
    CHECK(interactive.find("exec ") != std::string::npos);
    CHECK(interactive.find("--prompt-file") == std::string::npos);

    const auto codex = chaos::agent_shell_command(chaos::AgentKind::Codex, chaos::path_from_utf8("/usr/bin/codex"), prompt, &cwd, {}, chaos::GrokLaunchMode::Interactive);
    CHECK(codex.find("-C '/repo'") != std::string::npos);
    CHECK(codex.find("exec ") != std::string::npos);
    const auto claude = chaos::agent_shell_command(chaos::AgentKind::Claude, chaos::path_from_utf8("/usr/bin/claude"), prompt, &cwd, {}, chaos::GrokLaunchMode::Interactive);
    CHECK(claude.find("--add-dir '/repo'") != std::string::npos);
    const auto agy = chaos::agent_shell_command(chaos::AgentKind::Antigravity, chaos::path_from_utf8("/usr/bin/agy"), prompt, &cwd, {}, chaos::GrokLaunchMode::Interactive);
    CHECK(agy.find("--prompt-interactive") != std::string::npos);
    const auto cursor = chaos::agent_shell_command(chaos::AgentKind::Cursor, chaos::path_from_utf8("/usr/bin/cursor-agent"), prompt, &cwd, {}, chaos::GrokLaunchMode::Interactive);
    CHECK(cursor.find("--approve-mcps") != std::string::npos);
    CHECK(cursor.find("--trust") != std::string::npos);
    CHECK(cursor.find("cursor-agent") != std::string::npos);
    const auto opencode = chaos::agent_shell_command(chaos::AgentKind::OpenCode, chaos::path_from_utf8("/usr/bin/opencode"), prompt, &cwd, {}, chaos::GrokLaunchMode::Interactive);
    CHECK(opencode.find("--auto") != std::string::npos);
    CHECK(opencode.find("--prompt ") != std::string::npos);

    CHECK(chaos::applescript_string("say \"hi\"") == "\"say \\\"hi\\\"\"");
    const auto spaced_prompt = chaos::path_from_utf8("/tmp/my prompt.md");
    const auto spaced_cwd = chaos::path_from_utf8("/Users/me/my decomp");
    const auto spaced = chaos::grok_shell_command(bin, chaos::GrokLaunchMode::Run, spaced_prompt, &spaced_cwd, {});
    CHECK(spaced.find("cd '/Users/me/my decomp'") != std::string::npos);
    CHECK(spaced.find("--prompt-file '/tmp/my prompt.md'") != std::string::npos);
    const auto quoted = chaos::applescript_string(spaced);
    CHECK(quoted.front() == '"');
    CHECK(quoted.back() == '"');

    const auto primary = chaos::path_from_utf8("/tmp/primary-decomp");
    const auto work = chaos::path_from_utf8("/tmp/lagoon-agent-batch3");
    const auto isolated = chaos::with_repo_preamble_ex("BODY", &work, &primary);
    CHECK(isolated.find("isolated git worktree") != std::string::npos);
    CHECK(isolated.find("PRIMARY CLONE") != std::string::npos);
    CHECK(isolated.find("primary-decomp") != std::string::npos);
    CHECK(chaos::sanitize_worktree_slug("batch 3!") == "batch-3");
    CHECK(chaos::sanitize_worktree_slug("///") == "solo");
}

TEST_CASE("prompt files and worktree isolation") {
    TempDir dir;
    chaos::set_env_var("LAGOON_HOME", chaos::path_to_utf8(dir.path).c_str());
    chaos::set_env_var("LAGOON_AGENT_ISOLATE_WORKTREES", "0");
    CHECK_FALSE(chaos::agent_isolate_worktrees_enabled());
    chaos::set_env_var("LAGOON_AGENT_ISOLATE_WORKTREES", "true");
    CHECK(chaos::agent_isolate_worktrees_enabled());
    chaos::unset_env_var("LAGOON_AGENT_ISOLATE_WORKTREES");

    auto prompt = chaos::write_prompt_file("hello match");
    REQUIRE(prompt.ok());
    auto body = chaos::read_text_file(prompt.value());
    REQUIRE(body.ok());
    CHECK(body.value() == "hello match");
    const std::string batch1 = "batch1";
    const std::string batch2 = "batch2";
    auto first = chaos::write_prompt_file_tagged("batch one", &batch1);
    auto second = chaos::write_prompt_file_tagged("batch two", &batch2);
    REQUIRE(first.ok());
    REQUIRE(second.ok());
    CHECK(chaos::path_to_utf8(first.value()).find("last-agent-prompt-batch1.md") != std::string::npos);
    CHECK(chaos::read_text_file(first.value()).value() == "batch one");
    CHECK(chaos::read_text_file(dir.path / "last-agent-prompt.md").value() == "batch two");
    auto script = chaos::write_run_script("echo hello");
    REQUIRE(script.ok());
    auto script_body = chaos::read_text_file(script.value());
    REQUIRE(script_body.ok());
    CHECK(script_body.value().starts_with("#!/bin/zsh"));
    CHECK(script_body.value().find("echo hello") != std::string::npos);

    if (chaos::which_cmd("git")) {
        const auto repo = dir.path / "primary";
        std::filesystem::create_directories(repo / "extracted");
        REQUIRE(chaos::write_text_file(repo / "README", "hi").ok());
        REQUIRE(chaos::write_binary_file(repo / "extracted" / "x.bin", std::vector<std::uint8_t>{'r', 'o', 'm'}).ok());
        const auto git = *chaos::which_cmd("git");
        CHECK(chaos::run_command(git, {"-C", chaos::path_to_utf8(repo), "init"}, nullptr, true).ok());
        CHECK(chaos::run_command(git, {"-C", chaos::path_to_utf8(repo), "config", "user.email", "test@example.com"}, nullptr, true).ok());
        CHECK(chaos::run_command(git, {"-C", chaos::path_to_utf8(repo), "config", "user.name", "test"}, nullptr, true).ok());
        CHECK(chaos::run_command(git, {"-C", chaos::path_to_utf8(repo), "add", "."}, nullptr, true).ok());
        CHECK(chaos::run_command(git, {"-C", chaos::path_to_utf8(repo), "-c", "commit.gpgsign=false", "commit", "-m", "init"}, nullptr, true).ok());
        const std::string tag = "batch9";
        auto worktree = chaos::prepare_agent_worktree(repo, &tag);
        REQUIRE(worktree.ok());
        CHECK(std::filesystem::is_directory(worktree.value()));
        CHECK(chaos::path_to_utf8(worktree.value()).find("lagoon-agent-batch9") != std::string::npos);
        CHECK(std::filesystem::is_regular_file(worktree.value() / "README"));
        CHECK(std::filesystem::exists(worktree.value() / "extracted"));
        const auto exclude = chaos::run_command(git, {"-C", chaos::path_to_utf8(repo), "rev-parse", "--git-path", "info/exclude"}, nullptr, false);
        REQUIRE(exclude.ok());
        auto exclude_path = chaos::path_from_utf8(chaos::trim_copy(exclude.out));
        if (!exclude_path.is_absolute()) {
            exclude_path = repo / exclude_path;
        }
        const auto text = chaos::read_text_file(exclude_path);
        REQUIRE(text.ok());
        CHECK(text.value().find(".lagoon-worktrees/") != std::string::npos);
        (void)chaos::run_command(git, {"-C", chaos::path_to_utf8(repo), "worktree", "remove", "--force", chaos::path_to_utf8(worktree.value())}, nullptr, true);
    }
    chaos::unset_env_var("LAGOON_HOME");
}

TEST_CASE("repo resolution prefers the profile path") {
    TempDir dir;
    const auto repo = dir.path / "decomp";
    std::filesystem::create_directories(repo);
    const auto raw = chaos::path_to_utf8(repo);
    const std::string missing = "/nonexistent";
    const std::string url = "https://github.com/x/y";
    const auto got = chaos::resolve_repo_cwd(&raw, &missing, &url, nullptr);
    REQUIRE(got.has_value());
    CHECK(std::filesystem::equivalent(*got, repo));
}
