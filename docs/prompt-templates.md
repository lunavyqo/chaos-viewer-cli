# Prompt templates

`lagoon` ships **built-in** prompts plus optional user TOML templates. You can
pick them in the TUI and set a default.

| Built-in id | When to use |
|-------------|-------------|
| **`lagoon`** | **Default stock** — match task + **`author`** + **`matchProvenance`** + MATCH_RESULT attempt tree |
| **`lagoon-experimental`** | **Alias** of `lagoon` (older configs may still select `chaos-viewer` or `chaos-experimental`) |

Both built-ins render the same body. Custom user templates are never auto-switched.

## Where files live

Override the root with `LAGOON_HOME` (useful in tests). Otherwise:

```text
~/.config/lagoon/                 # or $XDG_CONFIG_HOME/lagoon
  config.toml                    # default_template = "lagoon"
  templates/
    short.toml                   # seeded example on first run
    my-style.toml                # your templates (id = file stem)
```

```bash
lagoon templates dir
lagoon templates list
lagoon templates default short    # set default
lagoon templates default          # print default
```

## TUI

On the **Prompt** page (`4`):

| Key | Action |
|-----|--------|
| `t` | Next template |
| `n` | **New** template: type an id, Enter → creates a Lagoon copy and opens the editor |
| `e` | **Edit** current user template in `$EDITOR` / nano (not the built-in) |
| `Shift+t` | Save current as default |
| `m` | **Model picker** (fixed list, like agent picker) → prefills `matchProvenance.model` |
| `y` | Cycle **reasoning** level: `high` → `medium` → `low` → `none` |
| `w` | Cycle **harness** preset: `grok-build` · `cursor-agent` · `claude-code` · `codex` · `opencode` · `antigravity` · `manual` |
| `c` | Copy rendered prompt |
| `g` | Launch the **default** coding agent in a new terminal (chaos stays open) |
| `Shift+g` | **Agent picker**: Grok / Codex / Claude / Cursor / OpenCode / Antigravity · enter launch · **`d`** set default |
| `d` | Toggle **stored near-miss drafts** (details `draft` and/or local `nearmiss/db.jsonl`) — off = ignore them |
| `h` | Toggle **decompiler** (Hex-Rays dump, Ghidra dump, live IDA MCP) |

### Provenance pickers (MATCH_RESULT)

On the Prompt page, **model / reasoning / harness** are pickers so you do not retype
them into every try. Selection is saved in `~/.config/lagoon/config.toml` and
prefilled into the stock `MATCH_RESULT.matchProvenance` block.

| Setting | Source | Keys |
|---------|--------|------|
| **model** | Fixed built-in list (picker menu) | **`m`** open · j/k · enter |
| **reasoning** | Fixed: `high` · `medium` · `low` · `none` | `y` |
| **harness** | Fixed presets (not free-form) | `w` |

Models (display → slug): Grok 4.5, Composer 2.5, Claude Sonnet 5,
Claude Opus 4.8/4.7/4.6, Claude Fable 5, GPT 5.6 Luna/Terra/Sol,
DeepSeek V4 Flash/Pro, GLM 5.2, Kimi K3, Hy3, StepFun 3.7, Muse Spark 1.1,
Gemini 3.5 Pro/Flash.

```toml
# ~/.config/lagoon/config.toml (written automatically by the TUI)
provenance_model = "grok-4.5"
provenance_reasoning = "high"
provenance_harness = "grok-build"
```

`lagoon prompt` also reads these values when rendering stock templates.

Built-in **`lagoon-cpp-migrate`** is for **already-matched** C++ language-mode
cleanup (review runbook, idiomatic readable C++, byte-match). See
[`cpp-migrate.md`](cpp-migrate.md). Toggle work mode with **`Shift+w`**
(Overview + Priorities switch together); Prompt **`t`** can still select the
template manually.

**Compiler / verify are not hard-coded in the CLI.** They come from the atlas
`project` block, with `local_repo`’s `tools/chaosviewer.config.json` overlaying
non-empty fields when present. Update that JSON (or regenerate the atlas) when
the decomp changes its matching pin.

**Fresh matching (no existing C):** turn **drafts off** (`d`) and optionally decompiler
off (`h`), so the prompt is disasm + verify only.

Decompiler scaffolds: Hex-Rays dumps in `hexrays_out/` (preferred) and/or Ghidra
`ghidra_out/` (see [`hexrays-mcp.md`](hexrays-mcp.md)). Live IDA MCP is better
when the launched agent has `decompile`. Toggle both with **`h`**. CLI:

```bash
lagoon prompt --id '…'                 # drafts + Ghidra on by default
lagoon prompt --id '…' --no-drafts     # ignore stored near-miss C
# Local tip C (sm64ds-shaped): set LAGOON_LOCAL_REPO=/path/to/decomp or cwd with nearmiss/db.jsonl
lagoon prompt --id '…' --no-ghidra     # ignore Hex-Rays + Ghidra + IDA MCP decompile
lagoon prompt --id '…' --ghidra-dir PATH
lagoon prompt --id '…' --hexrays-dir PATH
# One-off notes at the end (no new template; this process only — not saved):
lagoon prompt --id '…' --append "Prefer 2004/b56; do not open a second PR."
lagoon prompt --id '…' -A "…"          # short form; alias --quick-addition
```

### Quick addition (no new template, nothing saved)

Appends a `QUICK ADDITION` block after the stock/user prompt.

| Where | How |
|---|---|
| **TUI (primary)** | Prompt page · press **`a`** · type note · **enter**. Empty + enter clears. **Session RAM only** — never written to config/disk. Gone when you quit. Title shows `add:on` / `add:off`. |
| **CLI** | `lagoon prompt --append "…"` / `-A` / `--quick-addition` for that one command. |

Prefer this over inventing a full custom template for a short sticky note.

Title shows the template name; `★` means it is the saved default.

### Launch coding agents (`g` / `Shift+g`)

Supported CLIs (interactive TUI in a **separate terminal**):

| Agent | Binary | Notes |
|---|---|---|
| **Grok Build** (default) | `grok` | `--fullscreen` + bootstrap; opt-in headless via `grok_mode` |
| **Codex** | `codex` | `codex -C <repo> "<bootstrap>"` |
| **Claude Code** | `claude` | `claude --add-dir <repo> "<bootstrap>"` |
| **Cursor CLI** | `cursor-agent` | `cd <repo> && cursor-agent --approve-mcps --trust "<bootstrap>"` (IDA MCP via `~/.cursor/mcp.json`, not Grok’s config) |
| **OpenCode** | `opencode` | `cd <repo> && opencode --auto --prompt "<bootstrap>"` (IDA MCP via `~/.config/opencode/opencode.json`) |
| **Antigravity** | `agy` | `agy --add-dir <repo> --prompt-interactive "<bootstrap>"` |

Set the **local decomp path** so tools run in the right tree:

```bash
lagoon projects local-repo <id> /path/to/your-decomp
```

Resolution order for repo cwd + prompt preamble:

1. Profile `local_repo` in `projects.toml`
2. `grok_default_repo` in `config.toml` (shared fallback name)
3. Heuristic from a **local** atlas path (not GitHub URLs)

Optional keys in `~/.config/lagoon/config.toml`:

```toml
default_agent = "grok"            # grok | codex | claude | cursor | opencode | antigravity
grok_bin = "grok"
codex_bin = "codex"
claude_bin = "claude"
cursor_bin = "cursor-agent"
opencode_bin = "opencode"
antigravity_bin = "agy"
grok_mode = "interactive"         # Grok only: interactive | run (headless)
grok_extra_args = []
codex_extra_args = []
claude_extra_args = []
cursor_extra_args = []
opencode_extra_args = []
antigravity_extra_args = []
grok_default_repo = "~/src/my-decomp"
grok_terminal = "auto"            # auto | terminal | iterm | linux | windows
```

- Full match text is written to `~/.config/lagoon/last-agent-prompt.md` (and
  legacy `last-grok-prompt.md`). Agents get a short bootstrap pointing at that
  file so argv stays small.
- **Mass batcher:** **`g`** opens one agent window per non-empty batch. Multi-batch
  launches also write `last-agent-prompt-batchN.md` and
  `last-agent-run-batchN.command` so concurrent windows do not overwrite each
  other; the untagged paths still point at the last handoff.
- Launcher script: `~/.config/lagoon/last-agent-run.command` (macOS `open`).
- Prompt is always copied to the clipboard as a fallback (active / first batch).
- In the picker, **`d`** saves `default_agent` for next **`g`**.

### New template flow

1. Press **`n`** on Prompt.
2. Edit the id (default `my-template`; letters, digits, `-`, `_` only).
3. **Enter** writes `~/.config/lagoon/templates/<id>.toml` as an editable copy of the
   built-in Lagoon layout, then opens it in your editor.
4. Save and quit the editor. Chaos reloads the list and selects your new id.

Editor resolution: **`$VISUAL`**, then **`$EDITOR`**, then **`nano`**.

Examples:

```bash
export EDITOR=vim
export VISUAL='code -w'   # VS Code, wait until closed
```

## CLI

```bash
lagoon prompt --id 'arm9:0x02000000' --repo https://github.com/you/decomp
lagoon prompt --id '…' --template short

# Create + open in editor (same scaffold as TUI n)
lagoon templates new my-style
lagoon templates new my-style --name "My style"
lagoon templates new my-style --no-edit   # only write the file

# Edit an existing user template (default id if omitted)
lagoon templates edit my-style
lagoon templates edit
```

## User template format (TOML)

```toml
name = "Short"
description = "Optional blurb for templates list"

header = """
Match {n} {project_name} function(s).
Compiler: {compiler}
"""

# Required. Emitted once per batched function.
function = """
======================================================================
FUNCTION: {name}   module: {module}   addr: 0x{addrHex}   size: {size}
{section_verify}
{section_sibling}
{section_draft}
{section_disasm}
"""

footer = """
{section_claims}
Rules: {rules}
"""
```

Rendered as `header`, then each `function`, then `footer`, joined with blank lines
(`\n\n`). Empty `header` / `footer` are skipped.

### Placeholders — header / footer

| Token | Meaning |
|-------|---------|
| `{n}` | Batch size (or 1) |
| `{project_name}` | `project.name` |
| `{github}` | Project GitHub URL |
| `{github_target}` | ` to {github}` or empty |
| `{compiler}` `{setup}` `{rules}` `{read_first}` `{cpp_note}` `{near_miss_note}` | From atlas `project` block |
| `{claims_api}` | Claims API base if any |
| `{section_claims}` | Mandatory CLAIMS.md + cleanup (+ API key lines when session set) |

### Placeholders — function body

| Token | Meaning |
|-------|---------|
| `{name}` `{module}` `{id}` | Function identity |
| `{addr}` `{addrHex}` `{size}` `{sizeHex}` | Address / size |
| `{verify}` | Filled `project.verifyCommand` |
| `{section_verify}` | `VERIFY:` block or empty |
| `{sibling}` `{sim}` `{section_sibling}` | Scaffold sibling |
| `{floor}` `{section_floor}` `{div}` `{cat}` `{author}` | Metadata |
| `{draft}` `{draft_div}` `{section_draft}` | Near-miss draft (fenced) |
| `{disasm}` `{section_disasm}` | Annotated disassembly (truncated) |
| `{pool}` | Pool lines joined |

The built-in `lagoon` id is **not** a TOML file; it always uses the compiled
web-parity builder.
