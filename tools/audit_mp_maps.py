#!/usr/bin/env python3
"""
Phase 3A.1 Read-Only FrogLord Accuracy Audit for Restored Multiplayer Maps.

Audits mods/mp/{cavm,desm,skym,swpm}.map (plus retail ORGM/JUNM) against:
  - resources/tools/FrogLord-master/resources/games/frogger/images/1997-09-23-psx-build71.cfg
  - resources/tools/FrogLord-master/resources/games/frogger/forms/1997-09-12-psx-build57.cfg
  - src/game/frogvram.c (txl_cavm, txl_desm, txl_swpm, txl_skym)
  - src/game/LIBRARY.C (WAD & VLO bindings)
  - resources/discs/Frogger (USA)/Frogger (USA).bin (read-only VLO ts_id + WAD model checks)
"""

import pathlib
import re
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
USA_BIN = ROOT / "resources/discs/Frogger (USA)/Frogger (USA).bin"
FL_DIR = ROOT / "resources/tools/FrogLord-master/resources/games/frogger"

THEMES = {
    0: "GEN", 1: "CAV", 2: "DES", 3: "FOR", 4: "JUN",
    5: "ORG", 6: "ARN", 7: "SWP", 8: "SKY", 9: "SUB", 10: "VOL"
}
FL_FORM_SECTIONS = {
    0: "GENERAL", 1: "CAVE", 2: "DESERT", 3: "FOREST", 4: "JUNGLE",
    5: "ORIGINAL", 6: "RUINS", 7: "SWAMP", 8: "SKY", 9: "SUBURBIA", 10: "VOLCANO"
}

# Verified MAP_FT3/FT4/GT3/GT4 strides from src/game/mapdisp.h:171-253 (32-bit PS1 ABI):
# MAP_FT3=28B, MAP_FT4=28B, MAP_GT3=36B, MAP_GT4=40B; mp_tpage_id is u16 at offset +18.


def load_froglord_images():
    img_map = {}
    p = FL_DIR / "images/1997-09-23-psx-build71.cfg"
    for line in p.read_text(encoding="utf-8").splitlines():
        s = line.split("#")[0].strip()
        if "=" in s:
            k, v = s.split("=", 1)
            if k.strip().isdigit():
                img_map[int(k.strip())] = v.strip()
    return img_map


def load_froglord_forms():
    forms = {}
    cur = None
    p = FL_DIR / "forms/1997-09-12-psx-build57.cfg"
    for line in p.read_text(encoding="utf-8").splitlines():
        s = line.split("#")[0].strip()
        if not s:
            continue
        if s.startswith("[") and s.endswith("]"):
            cur = s[1:-1].strip()
            forms[cur] = []
        elif cur is not None:
            forms[cur].append(s)
    return forms


def load_txl_from_frogvram(name):
    txt = (ROOT / "src/game/frogvram.c").read_text(encoding="utf-8", errors="ignore")
    m = re.search(rf"MR_USHORT\s+{name}\s*\[\d+\]\s*=\s*\{{([^}}]+)\}}", txt)
    if not m:
        return []
    return [int(x) for x in re.findall(r"\d+", m.group(1))]


def read_iso_file(bin_path, target_name):
    with open(bin_path, "rb") as f:
        def read_sec(lba):
            f.seek(lba * 2352 + 24)
            return f.read(2048)
        pvd = read_sec(16)
        root_lba = struct.unpack_from("<I", pvd, 156 + 2)[0]
        root_sz = struct.unpack_from("<I", pvd, 156 + 10)[0]
        root = b"".join(read_sec(root_lba + i) for i in range((root_sz + 2047) // 2048))
        off = 0
        while off < len(root):
            rl = root[off]
            if rl == 0:
                off = ((off // 2048) + 1) * 2048
                continue
            nlen = root[off + 32]
            name = root[off + 33: off + 33 + nlen].decode("ascii", "ignore").split(";")[0]
            if name.upper() == target_name.upper():
                lba = struct.unpack_from("<I", root, off + 2)[0]
                sz = struct.unpack_from("<I", root, off + 10)[0]
                return lba, sz
            off += rl
    return None, None


def load_usa_mwi_and_mwd_info():
    txt = (ROOT / "src/win32/embedded_binaries.c").read_text(encoding="utf-8")
    m = re.search(r"frogpsx_mwi\[18368\]\s*=\s*\{([^}]+)\}", txt)
    mwi = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", m.group(1)))
    entries = []
    for i in range(574):
        vals = struct.unpack_from("<8I", mwi, i * 32)
        entries.append({
            "id": i, "flags": vals[1], "type": vals[2],
            "sector": vals[3], "file_size": vals[6], "real_size": vals[7]
        })
    mwd_lba, mwd_sz = read_iso_file(USA_BIN, "FROGPSX.MWD")
    return entries, mwd_lba


def read_mwd_entry(mwd_lba, entry):
    sec = mwd_lba + entry["sector"]
    sz = entry["file_size"]
    n_sec = (sz + 2047) // 2048
    out = bytearray()
    with open(USA_BIN, "rb") as f:
        for i in range(n_sec):
            f.seek((sec + i) * 2352 + 24)
            out.extend(f.read(2048))
    return bytes(out[:sz])


def parse_vlo_ts_ids(vlo_bytes):
    # MR_VLOFILE (MR_VRAM.H:73-95): ident(4), tx_cnt(4), tx_off(4), clut_cnt(4), clut_off(4)
    # MR_TXSETUP (24B): ts_vram_rect(8), ts_vram_offset(4), ts_id(u16 @ +12)
    if len(vlo_bytes) < 16:
        return set()
    tex_cnt, tex_off = struct.unpack_from("<II", vlo_bytes, 4)
    ids = set()
    for i in range(tex_cnt):
        off = tex_off + i * 24
        if off + 14 > len(vlo_bytes):
            break
        ts_id = struct.unpack_from("<H", vlo_bytes, off + 12)[0]
        ids.add(ts_id)
    return ids


def parse_wad_entries(wad_bytes):
    # MR_RESGROUP (src/api/MR_FILE.H:97-104): rg_resource_id(i32), rg_type_id(u32), rg_size(u32), rg_pad(u32) = 16 bytes
    out = []
    off = 0
    while off + 16 <= len(wad_bytes):
        rid, tid, sz, _pad = struct.unpack_from("<iIII", wad_bytes, off)
        if rid == -1:
            break
        off += 16
        payload = wad_bytes[off: off + sz]
        is_dum = (len(payload) >= 3 and payload[:3] == b"DUM")
        out.append((rid, tid, sz, is_dum))
        off += (sz + 3) & ~3
    return out


def parse_frogpsx_res_names():
    names = {}
    p = ROOT / "src/game/frogpsx.h"
    idx = 0
    for line in p.read_text(encoding="utf-8", errors="ignore").splitlines():
        s = line.strip()
        if s.startswith("#"):
            continue
        m = re.match(r"^(RES_[A-Z0-9_]+)\s*(?:=\s*(\d+))?\s*,?", s)
        if m:
            if m.group(2):
                idx = int(m.group(2))
            names[idx] = m.group(1)
            idx += 1
    return names


def audit_map(name, data, txl_name, vlo_res_id, wad_res_id, full_wad_res_id,
              entries, mwd_lba, img_map, fl_forms, res_names):
    print(f"\n================ {name.upper()} ({len(data)} B) ================")
    magic, flen, ver = struct.unpack_from("<4sII", data, 0)
    gen_off, grp_off, frm_off, ent_off, zon_off, pth_off = struct.unpack_from("<6I", data, 76)
    gh_id, sx, sz, srot, theme = struct.unpack_from("<4sHHHH", data, gen_off)
    timers = struct.unpack_from("<5H", data, gen_off + 12)
    persp = struct.unpack_from("<H", data, gen_off + 22)[0]
    cam_src = struct.unpack_from("<3h", data, gen_off + 24)
    cam_tgt = struct.unpack_from("<3h", data, gen_off + 32)
    print(f"  General: theme={theme}({THEMES.get(theme,'?')}) start=({sx},{sz}) rot={srot} persp={persp} timers={timers}")
    print(f"           cam_src={cam_src} cam_tgt={cam_tgt}")

    # Graphical sub-packets
    gr_id, lite_off, grou_off, poly_off, vrtx_off, grid_off, anim_off = struct.unpack_from("<4s6I", data, grp_off)
    gx, gz, gxlen, gzlen = struct.unpack_from("<4H", data, grid_off + 4)
    n_lights = struct.unpack_from("<I", data, lite_off + 4)[0]
    n_zones = struct.unpack_from("<I", data, zon_off + 4)[0]
    n_paths = struct.unpack_from("<I", data, pth_off + 4)[0]
    n_forms = struct.unpack_from("<H", data, frm_off + 4)[0]
    n_ents = struct.unpack_from("<H", data, ent_off + 8)[0]
    n_anims = struct.unpack_from("<I", data, anim_off + 4)[0]
    print(f"  Grid: {gx}x{gz} (tile {gxlen}x{gzlen}) | Lights={n_lights} Zones={n_zones} Paths={n_paths} Forms={n_forms} Ents={n_ents} MapAnims={n_anims}")

    # Lights summary
    for li in range(min(n_lights, 8)):
        lo = lite_off + 8 + li * 32
        if lo + 32 <= len(data):
            lt, lprio, lpar = struct.unpack_from("<BBH", data, lo)
            lcol = struct.unpack_from("<I", data, lo + 4)[0]
            lpos = struct.unpack_from("<3h", data, lo + 8)
            ldir = struct.unpack_from("<3h", data, lo + 16)
            print(f"    Light[{li}]: type={lt} prio={lprio} color=0x{lcol:06X} pos={lpos} dir={ldir}")

    # Parse Entities (EMTP: 4B id, 4B len, 2B num, 2B pad, then num * u32 offsets)
    # ENTITY struct (src/game/entity.h:135-146): en_form_grid_id(u16 @ +0), en_unique_id(u16 @ +2),
    # en_form_book_id(u16 @ +4), en_flags(u16 @ +6)
    ent_book_counts = {}
    for ei in range(n_ents):
        eoff = struct.unpack_from("<I", data, ent_off + 12 + ei * 4)[0]
        if eoff + 8 <= len(data):
            fgid, uid, fbid, eflags = struct.unpack_from("<HHHH", data, eoff)
            ent_book_counts[(fbid, fgid)] = ent_book_counts.get((fbid, fgid), 0) + 1

    theme_name = THEMES.get(theme, "GEN")
    fl_theme_forms = fl_forms.get(FL_FORM_SECTIONS.get(theme, "GENERAL"), [])
    fl_gen_forms = fl_forms.get("GENERAL", [])
    print("  Entities by Form Book:")
    for (fbid, fgid), cnt in sorted(ent_book_counts.items()):
        if fbid & 0x8000:
            idx = fbid & 0x7FFF
            fname = fl_gen_forms[idx] if idx < len(fl_gen_forms) else f"GEN[{idx}]"
        else:
            fname = fl_theme_forms[fbid] if fbid < len(fl_theme_forms) else f"{theme_name}[{fbid}]"
        print(f"    book=0x{fbid:04X} ({fname:24s}) form_grid={fgid:2d} x{cnt:3d}")

    # WAD info (MR_RES_TYPE_DEPACK_AUTO = 0x10, MR_RES_TYPE_DEPACK_MANUAL = 0x20 in MR_FILE.H)
    if wad_res_id is not None:
        we = entries[wad_res_id]
        if we["flags"] & 0x30:
            print(f"  Configured WAD {res_names.get(wad_res_id, wad_res_id)} (id={wad_res_id}): PP20-packed ({we['file_size']} -> {we['real_size']} B)")
        else:
            cfg_wad = parse_wad_entries(read_mwd_entry(mwd_lba, we))
            cfg_real = {rid for rid, tid, sz, dum in cfg_wad if not dum}
            cfg_dum = {rid for rid, tid, sz, dum in cfg_wad if dum}
            print(f"  Configured WAD {res_names.get(wad_res_id, wad_res_id)}: {len(cfg_real)} real models, {len(cfg_dum)} DUM stubs")

    # TXL Texture Audit against loaded retail VLOs (theme VLO + GEN_VRAM + FIXE_VRAM)
    txl = load_txl_from_frogvram(txl_name) if txl_name else []
    if txl:
        loaded_ts = set()
        for vid in [0, 560, vlo_res_id]:  # FIXE_VRAM(0), GEN_VRAM, Theme VLO
            if vid is not None and vid < len(entries):
                loaded_ts |= parse_vlo_ts_ids(read_mwd_entry(mwd_lba, entries[vid]))
        # Also find GEN_VRAM dynamically by name
        gen_vlo_ids = [rid for rid, rname in res_names.items() if rname in ("RES_FIXE_VRAM_VLO", "RES_GEN_VRAM_VLO", "RES_GENM_RAM_VLO")]
        for vid in gen_vlo_ids:
            loaded_ts |= parse_vlo_ts_ids(read_mwd_entry(mwd_lba, entries[vid]))
        bad_txl = [(i, tid, img_map.get(tid, "?")) for i, tid in enumerate(txl) if tid not in loaded_ts]
        print(f"  TXL {txl_name}[{len(txl)}]: {len(txl) - len(bad_txl)}/{len(txl)} resident in loaded VLOs")
        if bad_txl:
            print(f"    [!] NOT RESIDENT IN VLO ({len(bad_txl)}): {bad_txl[:12]}")

        # Check poly max texture index (MAP_FT3:16B/20B? Verify from POLY header!)
        counts = struct.unpack_from("<9H", data, poly_off + 4)
        ptrs = struct.unpack_from("<9I", data, poly_off + 24)
        # In Frogger MAP_FT3/FT4/GT3/GT4:
        # Let's infer record stride from adjacent ptrs!
        pnames = ["F3", "F4", "FT3", "FT4", "G3", "G4", "GT3", "GT4", "G2"]
        print(f"  Polys: " + ", ".join(f"{pnames[i]}={counts[i]}" for i in range(9) if counts[i]))
        # Check poly texture indices (MAP_FT3=28B, MAP_FT4=28B, MAP_GT3=36B, MAP_GT4=40B; mp_tpage_id @ +18)
        used_tpages = set()
        for idx, pname, stride in [(2, "FT3", 28), (3, "FT4", 28), (6, "GT3", 36), (7, "GT4", 40)]:
            c = counts[idx]
            p0 = ptrs[idx]
            if c > 0 and p0 > 0:
                for pi in range(c):
                    off = p0 + pi * stride + 18
                    if off + 2 <= len(data):
                        used_tpages.add(struct.unpack_from("<H", data, off)[0])
        oob = sorted(t for t in used_tpages if t >= len(txl))
        print(f"  Poly TXL indices: {len(used_tpages)} distinct (max={max(used_tpages) if used_tpages else -1}, txl_len={len(txl)}, oob={oob})")


def main():
    img_map = load_froglord_images()
    fl_forms = load_froglord_forms()
    res_names = parse_frogpsx_res_names()
    name_to_id = {v: k for k, v in res_names.items()}
    entries, mwd_lba = load_usa_mwi_and_mwd_info()

    targets = [
        ("cavm", ROOT / "mods/mp/cavm.map", "txl_cavm", name_to_id.get("RES_CAV_VRAM_VLO"),
         name_to_id.get("RES_THEME_CAV1_WAD"), name_to_id.get("RES_THEME_CAV_WAD")),
        ("desm", ROOT / "mods/mp/desm.map", "txl_desm", name_to_id.get("RES_DES_VRAM_VLO"),
         name_to_id.get("RES_THEME_DES1_WAD"), name_to_id.get("RES_THEME_DES_WAD")),
        ("swpm", ROOT / "mods/mp/swpm.map", "txl_swpm", name_to_id.get("RES_SWP_VRAM_VLO"),
         name_to_id.get("RES_THEME_SWP1_WAD"), name_to_id.get("RES_THEME_SWP_WAD")),
        ("skym", ROOT / "mods/mp/skym.map", "txl_skym", name_to_id.get("RES_SKY_VRAM_VLO"),
         name_to_id.get("RES_THEME_SKY2_WAD"), name_to_id.get("RES_THEME_SKY_WAD")),
    ]
    for name, path, txl, vlo, wad, fwad in targets:
        if path.exists():
            audit_map(name, path.read_bytes(), txl, vlo, wad, fwad,
                      entries, mwd_lba, img_map, fl_forms, res_names)


if __name__ == "__main__":
    main()
