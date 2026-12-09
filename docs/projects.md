# Where the atlas lives

`tools/bin/lagoon` belongs to the checkout that contains it. From that `tools/bin` directory, or from anywhere, it walks upward and looks for, in order:

1. `data/lagoon-db.json`
2. `lagoon-db.json`
3. `docs/lagoon-db.json`

That directory is the checkout agents launch in. If the file is under `data/` or `docs/`, the checkout is the parent of that folder.

```bash
cd /path/to/your-decomp
lagoon
lagoon stats
```

`--input` and `--repo` still override the file in the current directory:

```bash
lagoon --input path/to/lagoon-db.json
lagoon --repo https://github.com/you/your-decomp
```

`LAGOON_LOCAL_REPO` overrides the checkout when the atlas path is not the tree you want agents to edit. `grok_default_repo` in `~/.config/lagoon/config.toml` is the fallback when neither is set.

## Isolated agent worktrees

When you press **`g`**, lagoon does not point every window at the checkout itself. By default it runs:

```text
git -C <checkout> worktree add --detach <checkout>/.lagoon-worktrees/lagoon-agent-<batch>-<pid>-<ms>
```

and puts that path in the prompt as **LOCAL DECOMP REPOSITORY**. Each agent window gets its own directory so concurrent sessions cannot `git checkout` each other off a branch. `extracted/` and `build/` are symlinked from the primary clone when present. Lagoon appends `.lagoon-worktrees/` to the primary's **`.git/info/exclude`** (local only, not committed).

| Control | Effect |
|---|---|
| `agent_isolate_worktrees = true` in `config.toml` (default) | isolate on |
| `agent_isolate_worktrees = false` | agents share the checkout |
| env `LAGOON_AGENT_ISOLATE_WORKTREES=0` | disable for this process |
| env `LAGOON_AGENT_ISOLATE_WORKTREES=1` | force on |

```bash
git -C ~/path/to/decomp worktree list
git -C ~/path/to/decomp worktree prune
```

## Local config overlays atlas project metadata

When the checkout has `tools/lagoon.config.json` (or `lagoon.config.json` at the repo root), non-empty fields from that file win over the atlas `project` block when building prompts (compiler line, verify command, setup, rules, claims URLs).
