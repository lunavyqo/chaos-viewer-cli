//! ARM ELF32 wrappers so IDA's ELF loader picks ARM + the ROM VA.
//!
//! A header-only PT_LOAD (the first Chaos format) is enough for the *address*
//! but not the ISA: without `$a`/`$t` mapping symbols IDA auto-analysis often
//! starts the overlay in Thumb, Hex-Rays emits `JUMPOUT`, and `define_code`
//! only consumes 2 bytes. This writer always plants `$a` at the image base
//! and, when `symbols.txt` is available, `$t` at Thumb functions plus
//! `STT_FUNC` names so `decompile(addr)` works on a fresh `idb_open`.

use std::collections::BTreeMap;
use std::io;
use std::path::{Path, PathBuf};

const HDR: usize = 52;
const PH: usize = 32;
const SH: usize = 40;
const SYM: usize = 16;
const ALIGN: usize = 0x1000;

const SHT_PROGBITS: u32 = 1;
const SHT_SYMTAB: u32 = 2;
const SHT_STRTAB: u32 = 3;
const SHF_ALLOC: u32 = 2;
const SHF_EXECINSTR: u32 = 4;
const STB_LOCAL: u8 = 0;
const STB_GLOBAL: u8 = 1;
const STT_NOTYPE: u8 = 0;
const STT_FUNC: u8 = 2;
const SHN_UNDEF: u16 = 0;

/// One overlay function taken from `config/**/symbols.txt`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct OverlaySym {
    pub name: String,
    pub addr: u32,
    pub size: u32,
    pub thumb: bool,
}

/// True when `bytes` is missing, not ELF, or the old section-less wrapper
/// (no `$a` maps — IDA will guess Thumb).
pub fn elf_needs_arm_maps(bytes: &[u8]) -> bool {
    if bytes.len() < HDR || &bytes[0..4] != b"\x7fELF" {
        return true;
    }
    let shoff = u32::from_le_bytes(bytes[32..36].try_into().unwrap()) as usize;
    if shoff == 0 || shoff >= bytes.len() {
        return true;
    }
    // Cheap content check: mapping symbols live in .strtab after the payload.
    !bytes.windows(3).any(|w| w == b"$a\0")
}

/// Parse sm64ds `symbols.txt` function lines.
///
/// `name kind:function(arm|thumb,size=0xN) addr:0xADDR`
pub fn parse_symbols_txt(text: &str) -> Vec<OverlaySym> {
    let mut out = Vec::new();
    for line in text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let Some((name, rest)) = line.split_once(char::is_whitespace) else {
            continue;
        };
        let rest = rest.trim();
        let Some(kind) = rest.strip_prefix("kind:function(") else {
            continue;
        };
        let Some((spec, after)) = kind.split_once(')') else {
            continue;
        };
        let mut thumb = false;
        let mut size = 0u32;
        for part in spec.split(',') {
            let p = part.trim();
            if p.eq_ignore_ascii_case("thumb") {
                thumb = true;
            } else if let Some(h) = p.strip_prefix("size=") {
                size = parse_hex_u32(h).unwrap_or(0);
            }
        }
        let Some((_, addr_s)) = after.split_once("addr:") else {
            continue;
        };
        let Some(addr) = parse_hex_u32(addr_s.trim()) else {
            continue;
        };
        out.push(OverlaySym {
            name: name.to_string(),
            addr,
            size,
            thumb,
        });
    }
    out
}

fn parse_hex_u32(s: &str) -> Option<u32> {
    let t = s.trim();
    if let Some(h) = t.strip_prefix("0x").or_else(|| t.strip_prefix("0X")) {
        u32::from_str_radix(h, 16).ok()
    } else {
        t.parse().ok()
    }
}

/// `config/arm9/overlays/ovNNN/symbols.txt` (and a few nearby spellings).
pub fn overlay_symbols_path(repo: &Path, module: &str, n: u32) -> Option<PathBuf> {
    let cands = [
        repo.join(format!("config/arm9/overlays/{module}/symbols.txt")),
        repo.join(format!("config/arm9/overlays/ov{n:03}/symbols.txt")),
        repo.join(format!("config/arm9/overlays/ov{n}/symbols.txt")),
    ];
    cands.into_iter().find(|p| p.is_file())
}

pub fn load_overlay_syms(repo: &Path, module: &str, n: u32) -> Vec<OverlaySym> {
    let path = match overlay_symbols_path(repo, module, n) {
        Some(p) => p,
        None => return Vec::new(),
    };
    match std::fs::read_to_string(path) {
        Ok(text) => parse_symbols_txt(&text),
        Err(_) => Vec::new(),
    }
}

/// Delete IDA working files next to `elf` so a rewrite is not reopened as the
/// old Thumb-guessed database.
pub fn purge_ida_sidecars(elf: &Path) {
    let Some(name) = elf.file_name().and_then(|s| s.to_str()) else {
        return;
    };
    let Some(dir) = elf.parent() else {
        return;
    };
    for suf in [".i64", ".id0", ".id1", ".id2", ".nam", ".til", ".idb"] {
        let _ = std::fs::remove_file(dir.join(format!("{name}{suf}")));
    }
}

/// Minimal ELF32 ARM LE ET_EXEC so IDA's ELF loader picks ARM + `base`.
pub fn write_arm_le_elf(payload: &[u8], base: u32, dest: &Path) -> io::Result<()> {
    write_arm_le_elf_with_syms(payload, base, dest, &[])
}

/// Same as [`write_arm_le_elf`], plus `$a`/`$t` maps and `STT_FUNC` symbols.
pub fn write_arm_le_elf_with_syms(
    payload: &[u8],
    base: u32,
    dest: &Path,
    funcs: &[OverlaySym],
) -> io::Result<()> {
    let end = base.saturating_add(payload.len() as u32);
    let in_image = |addr: u32| addr >= base && addr < end;

    let mut maps: BTreeMap<u32, u8> = BTreeMap::new();
    maps.insert(base, b'a');
    for f in funcs {
        if !in_image(f.addr) {
            continue;
        }
        if f.thumb {
            maps.insert(f.addr, b't');
            let resume = f.addr.saturating_add(f.size);
            if resume > f.addr && resume <= end {
                maps.entry(resume).or_insert(b'a');
            }
        } else {
            maps.insert(f.addr, b'a');
        }
    }

    let mut shstr = vec![0u8];
    let off_text = shstr.len() as u32;
    shstr.extend_from_slice(b".text\0");
    let off_shstr = shstr.len() as u32;
    shstr.extend_from_slice(b".shstrtab\0");
    let off_str = shstr.len() as u32;
    shstr.extend_from_slice(b".strtab\0");
    let off_sym = shstr.len() as u32;
    shstr.extend_from_slice(b".symtab\0");

    let mut strtab = vec![0u8];
    let mut locals: Vec<(u32, u32, u32, u8, u16)> = Vec::new();
    // (st_name, st_value, st_size, st_info, st_shndx)
    for (&addr, &kind) in &maps {
        let name_off = strtab.len() as u32;
        strtab.push(b'$');
        strtab.push(kind);
        strtab.push(0);
        locals.push((
            name_off,
            addr,
            0,
            (STB_LOCAL << 4) | STT_NOTYPE,
            1, // .text
        ));
    }

    let first_global = 1 + locals.len(); // +1 for the null symbol
    let mut globals: Vec<(u32, u32, u32, u8, u16)> = Vec::new();
    for f in funcs {
        if !in_image(f.addr) || f.name.is_empty() {
            continue;
        }
        let name_off = strtab.len() as u32;
        strtab.extend_from_slice(f.name.as_bytes());
        strtab.push(0);
        let value = if f.thumb { f.addr | 1 } else { f.addr };
        globals.push((name_off, value, f.size, (STB_GLOBAL << 4) | STT_FUNC, 1));
    }

    let nsyms = 1 + locals.len() + globals.len();
    let payload_off = ALIGN;
    let after_payload = ALIGN + payload.len();
    let shstr_off = align_up(after_payload, 4);
    let str_off = align_up(shstr_off + shstr.len(), 4);
    let sym_off = align_up(str_off + strtab.len(), 4);
    let sh_off = align_up(sym_off + nsyms * SYM, 4);
    let total = sh_off + 5 * SH;

    let mut buf = vec![0u8; total];
    buf[0..4].copy_from_slice(b"\x7fELF");
    buf[4] = 1; // ELFCLASS32
    buf[5] = 1; // ELFDATA2LSB
    buf[6] = 1; // EV_CURRENT
    buf[16..18].copy_from_slice(&2u16.to_le_bytes()); // ET_EXEC
    buf[18..20].copy_from_slice(&40u16.to_le_bytes()); // EM_ARM
    buf[20..24].copy_from_slice(&1u32.to_le_bytes());
    buf[24..28].copy_from_slice(&base.to_le_bytes());
    buf[28..32].copy_from_slice(&(HDR as u32).to_le_bytes()); // e_phoff
    buf[32..36].copy_from_slice(&(sh_off as u32).to_le_bytes()); // e_shoff
    buf[36..40].copy_from_slice(&0x0500_0000u32.to_le_bytes()); // EF_ARM_EABI_VER5
    buf[40..42].copy_from_slice(&(HDR as u16).to_le_bytes());
    buf[42..44].copy_from_slice(&(PH as u16).to_le_bytes());
    buf[44..46].copy_from_slice(&1u16.to_le_bytes());
    buf[46..48].copy_from_slice(&(SH as u16).to_le_bytes());
    buf[48..50].copy_from_slice(&5u16.to_le_bytes());
    buf[50..52].copy_from_slice(&2u16.to_le_bytes()); // .shstrtab

    let o = HDR;
    buf[o..o + 4].copy_from_slice(&1u32.to_le_bytes()); // PT_LOAD
    buf[o + 4..o + 8].copy_from_slice(&(ALIGN as u32).to_le_bytes());
    buf[o + 8..o + 12].copy_from_slice(&base.to_le_bytes());
    buf[o + 12..o + 16].copy_from_slice(&base.to_le_bytes());
    let sz = payload.len() as u32;
    buf[o + 16..o + 20].copy_from_slice(&sz.to_le_bytes());
    buf[o + 20..o + 24].copy_from_slice(&sz.to_le_bytes());
    buf[o + 24..o + 28].copy_from_slice(&5u32.to_le_bytes()); // PF_R|PF_X
    buf[o + 28..o + 32].copy_from_slice(&(ALIGN as u32).to_le_bytes());

    buf[payload_off..payload_off + payload.len()].copy_from_slice(payload);
    buf[shstr_off..shstr_off + shstr.len()].copy_from_slice(&shstr);
    buf[str_off..str_off + strtab.len()].copy_from_slice(&strtab);

    write_sym(&mut buf, sym_off, 0, 0, 0, 0, SHN_UNDEF);
    for (i, &(name, val, size, info, shndx)) in locals.iter().enumerate() {
        write_sym(
            &mut buf,
            sym_off + (1 + i) * SYM,
            name,
            val,
            size,
            info,
            shndx,
        );
    }
    for (i, &(name, val, size, info, shndx)) in globals.iter().enumerate() {
        write_sym(
            &mut buf,
            sym_off + (first_global + i) * SYM,
            name,
            val,
            size,
            info,
            shndx,
        );
    }

    // [0] NULL
    // [1] .text
    write_shdr(
        &mut buf,
        sh_off + SH,
        off_text,
        SHT_PROGBITS,
        SHF_ALLOC | SHF_EXECINSTR,
        base,
        payload_off as u32,
        payload.len() as u32,
        0,
        0,
        4,
        0,
    );
    // [2] .shstrtab
    write_shdr(
        &mut buf,
        sh_off + 2 * SH,
        off_shstr,
        SHT_STRTAB,
        0,
        0,
        shstr_off as u32,
        shstr.len() as u32,
        0,
        0,
        1,
        0,
    );
    // [3] .strtab
    write_shdr(
        &mut buf,
        sh_off + 3 * SH,
        off_str,
        SHT_STRTAB,
        0,
        0,
        str_off as u32,
        strtab.len() as u32,
        0,
        0,
        1,
        0,
    );
    // [4] .symtab
    write_shdr(
        &mut buf,
        sh_off + 4 * SH,
        off_sym,
        SHT_SYMTAB,
        0,
        0,
        sym_off as u32,
        (nsyms * SYM) as u32,
        3, // link = .strtab
        first_global as u32,
        4,
        SYM as u32,
    );

    if let Some(parent) = dest.parent() {
        std::fs::create_dir_all(parent)?;
    }
    std::fs::write(dest, &buf)
}

fn align_up(n: usize, a: usize) -> usize {
    (n + a - 1) & !(a - 1)
}

fn write_sym(buf: &mut [u8], off: usize, name: u32, val: u32, size: u32, info: u8, shndx: u16) {
    buf[off..off + 4].copy_from_slice(&name.to_le_bytes());
    buf[off + 4..off + 8].copy_from_slice(&val.to_le_bytes());
    buf[off + 8..off + 12].copy_from_slice(&size.to_le_bytes());
    buf[off + 12] = info;
    buf[off + 13] = 0;
    buf[off + 14..off + 16].copy_from_slice(&shndx.to_le_bytes());
}

#[allow(clippy::too_many_arguments)]
fn write_shdr(
    buf: &mut [u8],
    off: usize,
    name: u32,
    typ: u32,
    flags: u32,
    addr: u32,
    offset: u32,
    size: u32,
    link: u32,
    info: u32,
    addralign: u32,
    entsize: u32,
) {
    buf[off..off + 4].copy_from_slice(&name.to_le_bytes());
    buf[off + 4..off + 8].copy_from_slice(&typ.to_le_bytes());
    buf[off + 8..off + 12].copy_from_slice(&flags.to_le_bytes());
    buf[off + 12..off + 16].copy_from_slice(&addr.to_le_bytes());
    buf[off + 16..off + 20].copy_from_slice(&offset.to_le_bytes());
    buf[off + 20..off + 24].copy_from_slice(&size.to_le_bytes());
    buf[off + 24..off + 28].copy_from_slice(&link.to_le_bytes());
    buf[off + 28..off + 32].copy_from_slice(&info.to_le_bytes());
    buf[off + 32..off + 36].copy_from_slice(&addralign.to_le_bytes());
    buf[off + 36..off + 40].copy_from_slice(&entsize.to_le_bytes());
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parse_arm_and_thumb_lines() {
        let text = "\
func_a kind:function(arm,size=0xf8) addr:0x021190a4
func_t kind:function(thumb,size=0x20) addr:0x0200406a
data_x kind:data(any) addr:0x0211d780
";
        let s = parse_symbols_txt(text);
        assert_eq!(s.len(), 2);
        assert!(!s[0].thumb && s[0].size == 0xf8 && s[0].addr == 0x0211_90a4);
        assert!(s[1].thumb && s[1].addr == 0x0200_406a);
    }

    #[test]
    fn old_header_only_elf_needs_rewrite() {
        let dir = tempfile::tempdir().unwrap();
        let dest = dir.path().join("old.elf");
        // Recreate the first Chaos format: PH only, e_shoff = 0.
        let mut buf = vec![0u8; ALIGN + 4];
        buf[0..4].copy_from_slice(b"\x7fELF");
        buf[4] = 1;
        buf[5] = 1;
        buf[6] = 1;
        buf[16..18].copy_from_slice(&2u16.to_le_bytes());
        buf[18..20].copy_from_slice(&40u16.to_le_bytes());
        buf[20..24].copy_from_slice(&1u32.to_le_bytes());
        buf[24..28].copy_from_slice(&0x0211_3ee0u32.to_le_bytes());
        buf[28..32].copy_from_slice(&(HDR as u32).to_le_bytes());
        // e_shoff left 0
        assert!(elf_needs_arm_maps(&buf));
        write_arm_le_elf(b"\x00\x00\xa0\xe1", 0x0211_3ee0, &dest).unwrap();
        let neu = std::fs::read(&dest).unwrap();
        assert!(!elf_needs_arm_maps(&neu), "new ELF must carry $a");
        assert!(neu.windows(3).any(|w| w == b"$a\0"));
    }

    #[test]
    fn thumb_func_gets_dollar_t_and_bit0() {
        let dir = tempfile::tempdir().unwrap();
        let dest = dir.path().join("mix.elf");
        let payload = vec![0u8; 0x40];
        let funcs = [
            OverlaySym {
                name: "arm_fn".into(),
                addr: 0x0200_0000,
                size: 0x20,
                thumb: false,
            },
            OverlaySym {
                name: "thm_fn".into(),
                addr: 0x0200_0020,
                size: 0x10,
                thumb: true,
            },
        ];
        write_arm_le_elf_with_syms(&payload, 0x0200_0000, &dest, &funcs).unwrap();
        let b = std::fs::read(&dest).unwrap();
        assert!(b.windows(3).any(|w| w == b"$a\0"));
        assert!(b.windows(3).any(|w| w == b"$t\0"));
        assert!(b.windows(6).any(|w| w == b"arm_fn"));
        assert!(b.windows(6).any(|w| w == b"thm_fn"));
        // Thumb STT_FUNC value has bit 0 set.
        let want = 0x0200_0021u32.to_le_bytes();
        assert!(b.windows(4).any(|w| w == want));
    }
}
