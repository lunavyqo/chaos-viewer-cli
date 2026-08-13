# Hex-Rays / IDA: live MCP + dumped C

Two complementary ways to feed Hex-Rays into matching. **MCP is better for
interactive agents**; **dumps** still help prompts and agents with no MCP.

Neither is a match. Rewrite until `match.py` / the pin says MATCH.

## Why both

| Path | When | How |
|---|---|---|
| **Live MCP** | Chaos **`g`** launches Grok (or another client) that has IDA tools | Agent calls `decompile` / `disasm` / `idb_open` **during** the session |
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

Chaos **`g`** starts `grok`, which reads `~/.grok/config.toml`, so those tools
show up in the match session.

Typical agent calls:

1. `idb_open` on `extracted/arm9_dec.bin` or the overlay bin  
2. `decompile` the function **virtual address** from the prompt  

Load **ARM little-endian**. sm64ds ARM9 image base is often **`0x02004000`**.

## Dumps (`hexrays_out/`)

Same names as Ghidra dumps:

```text
local_repo/hexrays_out/0x020c4684.c
```

Resolution: `$CHAOS_HEXRAYS_DIR` → `local_repo/hexrays_out` → `./hexrays_out`.  
CLI: `chaos prompt --hexrays-dir PATH`.

If both a Hex-Rays dump and a Ghidra dump exist, **Hex-Rays is pasted first**.

A one-off export from IDA (Hex-Rays window → file), or a small idalib script,
is enough. Do not commit dumps as matches.

## Chaos controls

- Prompt **`h`**: decompiler ON/OFF (Hex-Rays dump + Ghidra + IDA MCP decompile)
- Title still says `Ghidra:on/off` for that toggle (same key)

See also [`prompt-templates.md`](prompt-templates.md) and [`ecosystem.md`](ecosystem.md).
