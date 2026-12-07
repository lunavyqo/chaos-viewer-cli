# Hex-Rays / IDA: live MCP + dumped C

Two complementary ways to feed Hex-Rays into matching. **MCP is better for
interactive agents**; **dumps** still help prompts and agents with no MCP.

Neither is a match. Rewrite until `match.py` / the pin says MATCH.

## Why both

| Path | When | How |
|---|---|---|
| **Live MCP** | Chaos **`g`** launches Grok (or another client) that has IDA tools | Agent `idb_open`s the bin, then `decompile` (**Hex-Rays C**, same job as Ghidra). Do **not** use MCP `disasm` as the substitute |
| **Dumps** | Offline, or you want C **in the prompt** like Ghidra | `hexrays_out/0xADDR.c` attached when Prompt **`h`** is on |

MCP sees the current IDA database (types you fixed, current cursor). A dump is a
snapshot. Use MCP when the agent can; dumps when you want pasteable C or no MCP.

Stock prompts tell the agent both: prefer live `decompile` if the tools exist;
else use HEX-RAYS / GHIDRA blocks. **`h` off** forbids MCP decompile **and**
both dump folders.

## Live MCP (recommended)

You already have **IDA Professional 9.4** and **hexarm** (ARM Hex-Rays).

The usual server is [mrexodia/ida-pro-mcp](https://github.com/mrexodia/ida-pro-mcp)
(`idalib-mcp`, not the deprecated GUI plugin).

Needs **Python ≥ 3.11** and **`uv`**. Then:

```bash
uv run "/Applications/IDA Professional 9.4.app/Contents/MacOS/idalib/python/py-activate-idalib.py"

grok mcp add ida -- uv run idalib-mcp --stdio
grok mcp doctor ida
```

Chaos **`g`** starts the selected agent. **Grok** reads `~/.grok/config.toml`.
**Cursor CLI** does **not** — it only loads `~/.cursor/mcp.json` (or a
project `.cursor/mcp.json`). Put the same `ida` stdio server there:

```json
{
  "mcpServers": {
    "ida": {
      "command": "/Users/YOU/.local/share/ida-pro-mcp/bin/python",
      "args": ["-m", "ida_pro_mcp.idalib_supervisor", "--stdio"]
    }
  }
}
```

Then `cursor-agent mcp list` should show `ida: ready`. Chaos launches Cursor
with `--approve-mcps` so that server is loaded.

**OpenCode** loads `~/.config/opencode/opencode.json` (not Grok or Cursor). Example:

```json
{
  "$schema": "https://opencode.ai/config.json",
  "mcp": {
    "ida": {
      "type": "local",
      "command": [
        "/Users/YOU/.local/share/ida-pro-mcp/bin/python",
        "-m",
        "ida_pro_mcp.idalib_supervisor",
        "--stdio"
      ],
      "enabled": true,
      "timeout": 120000
    }
  }
}
```

`opencode mcp list` should show `ida`. Chaos launches OpenCode with `--auto`
so tool/MCP permissions are not blocked.

Typical agent calls (stock prompt now spells this out):

`idb_list()` **empty is normal**. idalib-mcp starts with no database. That is
not a reason to skip.

1. `idb_list()` — reuse a session if this module is already open  
2. If empty: `idb_open` the file named in the per-function IDA block.
   `preferred_session_id` = atlas module name (`arm9`, `ov001`, …).
   `idb_open` **cannot** set processor or image base.
   - arm9 → `extracted/arm9_dec.bin` (base **`0x02004000`**)  
   - overlay → **`extracted/ida/ovNNN.elf`** (Lagoon writes this ARM ELF at the
     ROM load address from `overlays.yaml`). **Do not** open a raw overlay
     `.bin` — IDA loads it at `0x0` as the wrong ISA; `define_code` /
     `decompile` fail. Delete any sibling `*.bin.i64` from a raw open
     (poisoned).  
3. `decompile(ROM addr, database=<session id from idb_open>)`  
   Paths are **not** valid as `database=`. Every later IDA call needs that id.
   If warmup `imagebase` is `0x0`, decompile the **file offset**
   (`addr - image_base`) only as a last resort.
4. First `decompile` is a guess. If the C is mushy, fix bounds/types then
   `force_recompile` + `decompile` again. Hex-Rays is a helper — still rewrite
   and verify; do not only massage decompiler C.

## Dumps (`hexrays_out/`)

Same names as Ghidra dumps:

```text
local_repo/hexrays_out/0x020c4684.c
```

Resolution: `$LAGOON_HEXRAYS_DIR` → `local_repo/hexrays_out` → `./hexrays_out`.  
CLI: `lagoon prompt --hexrays-dir PATH`.

If both a Hex-Rays dump and a Ghidra dump exist, **Hex-Rays is pasted first**.

A one-off export from IDA (Hex-Rays window → file), or a small idalib script,
is enough. Do not commit dumps as matches.

## Chaos controls

- Prompt **`h`**: decompiler ON/OFF (Hex-Rays dump + Ghidra + IDA MCP decompile)
- Title shows `decompiler:on/off` for that toggle (same key)

See also [`prompt-templates.md`](prompt-templates.md) and [`ecosystem.md`](ecosystem.md).
