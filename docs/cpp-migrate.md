# C++ migrate / readable remake (Phase 1)

This CLI supports the sm64ds **C++ language-mode** cleanup: already-matched
functions whose *description* is still flat C / hand-spelled mangled names.

Authoritative decomp docs (open these in `local_repo`):

| Doc | Role |
|---|---|
| `notes/runbook-type-reconstruction.md` | **The runbook** — ladder (rung 0→3), safety model, procedure, dead ends |
| `notes/plan-cpp-language-mode.md` | Phased backlog and sequencing |
| `notes/cpp-naming-guide.md` | Mangling / naming |

## What “Stage 1” means

Discord “stage 1” = **Phase 1** in `plan-cpp-language-mode.md`:

> **Phase 1 — SDK namespaces** (layout-free) — zero layout risk.

- Mangled prefixes with **no** `include/<Name>.h` **and no** ctor/dtor → treated as
  **namespaces** (not classes).
- Reported by `python3 tools/langmode_audit.py` as **layout-free**.
- Example migration:

```cpp
//cpp
// @symbol _ZN2GX10EndLoadTexEv
namespace GX { void EndLoadTex() { /* body often unchanged */ } }
```

- Goal: prove **audit → migrate → byte-verify** at the smallest blast radius.
- Work list: `python3 tools/langmode_audit.py --list layout-free`

## Work mode (not a filter, not a 5th priority)

C++ migrate is a **separate task mode** from matching:

| | **Match** (default) | **C++ migrate** |
|---|---|---|
| Toggle | **`Shift+w`** | **`Shift+w`** |
| Overview | modules/functions + match filter `m` | **only layout-free** candidates |
| Priorities | Nearly / Scaffolded / Biggest / Smallest (`n`) | layout-free worklist; `n` = sort only |
| Prompt template | `lagoon` | auto `lagoon-cpp-migrate` |

Header shows `mode:MATCH` or `mode:CPP`.

## Built-in template: `lagoon-cpp-migrate`

Prompt instructs the agent to:

1. **Review the runbook** (and the plan).
2. Write **idiomatic, readable C++** that still **byte-matches** the retail ROM.
3. Emphasize **Phase 1** (layout-free) by default.

### TUI

1. Set **local_repo** to the decomp checkout (Projects · `r`).
2. Press **`Shift+w`** → **C++ migrate**.
3. Use **Overview** (modules of layout-free work) and/or **Priorities** (full list).
4. **`b`** batch · Prompt · **`g`** launch.

### CLI

```bash
# List Phase 1 candidates that appear in the atlas (not a Match priority)
export LAGOON_LOCAL_REPO=~/path/to/sm64ds-decomp
lagoon list --priority cpp-phase1 --limit 25
# aliases: layout-free | cpp-migrate | phase1

# Render migrate prompt for one atlas id
lagoon prompt --id 'arm9:0x…' --template lagoon-cpp-migrate
lagoon prompt --id '…' --template lagoon-cpp-migrate --cpp-phase phase1
```

## Tools (Tools page)

Detected under `local_repo` when present:

- `langmode_audit.py` — Phase 1 list + ratchet
- `gen_header.py` — header differential (later phases)
- `eligible.py` — enrollment bracket
- `header_cpp_sweep.py` / `affected_src.py` — safety before header retypes

## Definition of done (agent)

Same as the runbook: verify **MATCH** under the project pin (sm64ds: **2004/b56**),
no silent layout lies, keep `// @symbol`, do not move+rewrite in one commit.
