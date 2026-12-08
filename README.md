# Lagoon

A terminal progress atlas for matching-decompilation projects. Point it at any
project that publishes a Lagoon atlas (`lagoon-db.json`), then browse modules
and functions, rank what is worth matching next, build AI matching prompts, and
watch optional live claims.

Inspired by [tangosdev/chaos-viewer](https://github.com/tangosdev/chaos-viewer).
Schema-compatible with that project's `ADAPTING.md` data format.

## Status

**v0.1.0** — Binary name: `lagoon`. Atlases are `lagoon-db.json`.

## Install

### Prebuilt binaries (recommended)

Download the archive for your platform from
[GitHub Releases](https://github.com/lunavyqo/chaos-viewer-cli/releases):

| Platform | Archive |
|---|---|
| Linux x86_64 | `linux-x64` |
| Windows x86_64 | `windows-x64` |
| macOS Intel | `macos-x64` |
| macOS Apple Silicon | `macos-arm64` |

Unpack and put `lagoon` (or `lagoon.exe`) on your `PATH`.

### From source

## Features

- Load atlas data from a local path, raw JSON URL, or GitHub repo (probes the same
  locations as the web viewer); **multiple saved projects** with switch / resume
  and per-project **conventions** (`default` full tracking; `experimental` is an alias)
- Overview: modules + functions on top, **detail pane** underneath; **`m`**
  filters all / unmatched only / matched only; **`s`** sorts modules (name,
  worst/best by unmatched left, most functions, most bytes)
- **Tools page (`5`)**: card catalog of typical decomp instruments (what each
  does / changes); ★ when found under project `local_repo`. Hex-Rays: live IDA
  MCP on the launched agent **and** optional `hexrays_out/` dumps ([docs](docs/hexrays-mcp.md))
- Priority lists (Match mode): nearly done, best scaffolded, biggest / smallest
- **Work mode `Shift+w`**: Match vs **C++ migrate** (Phase 1 layout-free via
  `langmode_audit.py`) — Overview + Priorities both follow the mode
- Prompt builder with **mass batcher** (multiple slots of max 16; **`,`**/**`.`**
  switch; **`+`** new empty batch; overflow auto-opens batch 2+), clipboard copy
  of the active slot,
  **`g`** / **`Shift+g`** to launch **Grok / Codex / Claude / Cursor / OpenCode / Antigravity** —
  one separate terminal window per non-empty batch (set `local_repo` per
  project; default agent configurable), and **`Shift+b`** clear active batch;
  **multiple templates** (built-in `lagoon` = match + provenance /
  attempt tree; `lagoon-experimental` is an alias; **`lagoon-cpp-migrate`** =
  readable C++ remake per the decomp runbook; user TOML under
  `~/.config/lagoon/templates`)
- Optional **pluggable claims** coordination: any HTTP coordinator via
  `project.claimsApi` (sm64ds uses tangos.dev) + `CLAIMS.md` merge; TUI can
  **sign in / try-lock / renew / release** like the web viewer (`L` selected,
  `A` all batches / Claims page)

## Requirements

- CMake 3.25+, Ninja, and Clang with C++20 (`clang++`)
- On Windows, Clang from LLVM-MinGW (UCRT)
- On Linux and macOS, libcurl (development headers at build time)
- Network access for remote data / claims (optional for pure local files)

```bash
cmake --preset release
cmake --build --preset release
./build/release/lagoon --help
```

## Usage

```bash
# Interactive TUI (default)
lagoon
lagoon --input path/to/lagoon-db.json
lagoon --input https://example.com/lagoon-db.json
lagoon --repo https://github.com/you/your-decomp

# Multi-repo profiles (saved under ~/.config/lagoon/projects.toml)
lagoon projects add sm64ds --source https://github.com/you/sm64ds-decomp --use-now
# Local decomp checkout for Grok launch (g in TUI) — independent of atlas URL
lagoon projects local-repo sm64ds ~/path/to/sm64ds-decomp
lagoon projects list
lagoon --project sm64ds
# TUI: p opens the projects hub; active project resumes on next launch

# Non-interactive
lagoon generate --asm path/to/asm
lagoon stats --input path/to/lagoon-db.json
lagoon list --input path/to/lagoon-db.json --priority nearly
lagoon prompt --input path/to/lagoon-db.json --id 'module:0x02000000'
lagoon prompt --id '…' --template short
lagoon templates list
lagoon templates default short
```

Prompt templates: [`docs/prompt-templates.md`](docs/prompt-templates.md).
C++ migrate / Phase 1: [`docs/cpp-migrate.md`](docs/cpp-migrate.md). In the
TUI Prompt page: **`t`** cycles, **`n`** new template, **`e`** edit current
user template (`$EDITOR`/`nano`), **`Shift+t`** sets the default. For
match provenance, **`m`** opens the model picker; **`y`** / **`w`**
cycle reasoning · harness (prefilled into `MATCH_RESULT`).

### Claims (optional, pluggable)

The coordinator URL comes from the atlas (`project.claimsApi`), or `--api`:

```bash
# List locks (API + CLAIMS.md)
lagoon claims list --repo https://github.com/you/your-decomp

# Write path (any coordinator that implements try-lock / renew / release)
export LAGOON_CLAIMS_API_KEY='…'          # or LAGOON_CLAIMS_SESSION / LAGOON_CLAIMS_KEY
export LAGOON_CLAIMS_HANDLE='your-name'
lagoon claims try-lock --module arm9 --start 0x2000000 --end 0x2000100 --note 'matching'
lagoon claims renew --id clm_…
lagoon claims release --id clm_…
lagoon claims instructions --repo …
```

In the TUI: **`r`** refreshes claims; prompts include the agent lock footer when
a session is set. See [`docs/claims-api.md`](docs/claims-api.md) for the generic
contract (so you can run **your own** coordinator or use someone else’s).

## Data format

See [`docs/schema.md`](docs/schema.md), [`docs/claims-api.md`](docs/claims-api.md),
and upstream
[ADAPTING.md](https://github.com/tangosdev/chaos-viewer/blob/master/ADAPTING.md).

**System maps:**
[`docs/architecture.md`](docs/architecture.md) (lagoon-focused) ·
[`docs/ecosystem.md`](docs/ecosystem.md) (full stack around a generic decomp
repo: tools by role, ledgers, agents, web viewer).

## Development

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug --output-on-failure
```

See [`CONTRIBUTING.md`](CONTRIBUTING.md).

## License

MIT. See [`LICENSE`](LICENSE). Compatible with and inspired by Chaos Viewer (MIT).

No ROMs or game assets are included. Progress data comes only from files or URLs
you supply.
