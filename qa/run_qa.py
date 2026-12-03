"""Unified Automated QA Runner for Frogger (1997) Windows 11 Native Recomp.

Usage:
  python qa/run_qa.py --mode quick   # ~25s: 1 map per zone + menus + gameplay/parity checks
  python qa/run_qa.py --mode full    # ~2 min: ALL 38 retail maps + menus + full suite

All artifacts are written under %TEMP%/frogger_qa/<timestamp>/ so the workspace stays clean.
"""

import argparse
import datetime
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Tuple

QA_DIR = Path(__file__).resolve().parent
WORKSPACE_ROOT = QA_DIR.parent
sys.path.insert(0, str(QA_DIR))

from maps_retail import (
    ALL_RESTORED_MAPS,
    ALL_RETAIL_MAPS,
    QUICK_RESTORED_MAPS,
    QUICK_RETAIL_MAPS,
    MapEntry,
)
from detectors.visual import (
    analyze_even_odd_pair,
    analyze_screenshot,
    build_contact_sheet,
    build_hud_crop_sheet,
    check_widescreen_fade_coverage,
)
from detectors.gameplay import (
    run_5frog_completion_check,
    run_60fps_parity_check,
    run_vol3_death_switch_check,
)
from detectors.stability import check_crash_artifacts, validate_qa_report


def run_frogger(exe_path: Path, args: List[str], timeout_s: int = 30) -> Tuple[int, str, str]:
    try:
        proc = subprocess.run(
            [str(exe_path)] + args,
            cwd=str(WORKSPACE_ROOT),
            capture_output=True,
            text=True,
            timeout=timeout_s,
        )
        return proc.returncode, proc.stdout, proc.stderr
    except subprocess.TimeoutExpired:
        return -99, "", "TIMEOUT"


def test_map(exe_path: Path, entry: MapEntry, run_dir: Path, extra_args: List[str], tag: str = "") -> Dict:
    suffix = f"_{tag}" if tag else ""
    stem = f"map_{entry.map_id:02d}_{entry.code}{suffix}"
    shot = run_dir / f"{stem}.bmp"
    pair_prefix = run_dir / f"{stem}_pair"
    rep = run_dir / f"{stem}.json"

    # Run 155 logic frames past GAME_START_TIME_SLOW (120) + intro swingout,
    # inject a live hop via playable_hop, and verify playable_reached=true (no crash).
    args = [
        "--map", str(entry.map_id),
        "--smoke-test", "155",
        "--qa-script", "playable_hop",
        "--screenshot", str(shot),
        "--qa-pair-diff", str(pair_prefix),
        "--qa-report", str(rep),
    ] + extra_args

    rc, stdout, stderr = run_frogger(exe_path, args, timeout_s=35)
    report_data = json.loads(rep.read_text(encoding="utf-8")) if rep.exists() else {}

    issues = []
    if rc != 0:
        issues.append(f"Non-zero exit code rc={rc}")
    issues.extend(
        validate_qa_report(report_data, expect_bgm=True, is_dark=entry.is_dark, expect_playable=True)
    )

    vis = {}
    if shot.exists():
        vis = analyze_screenshot(shot, is_dark=entry.is_dark)
        issues.extend(vis.get("issues", []))
    else:
        issues.append("Screenshot not produced")

    pair = {}
    f0 = Path(f"{pair_prefix}_f0.bmp")
    f1 = Path(f"{pair_prefix}_f1.bmp")
    if f0.exists() and f1.exists():
        diff_png = run_dir / f"{stem}_diff.png"
        pair = analyze_even_odd_pair(f0, f1, diff_out_path=diff_png)
        # In gameplay with moving entities, small diff is normal; huge whole-screen flash is not
        if pair.get("mean_diff", 0.0) > 25.0:
            issues.append(f"High even/odd frame flicker (mean_diff={pair['mean_diff']})")

    return {
        "map_id": entry.map_id,
        "code": entry.code,
        "zone": entry.zone,
        "is_mp": entry.is_mp,
        "tag": tag,
        "ok": len(issues) == 0,
        "rc": rc,
        "issues": issues,
        "screenshot": str(shot),
        "visual": vis,
        "pair": pair,
        "telemetry": report_data,
    }


def test_menu_or_script(
    exe_path: Path,
    name: str,
    stem: str,
    args: List[str],
    run_dir: Path,
    check_fade: bool = False,
    check_pair_strict: bool = False,
    expect_pause_mode: int = -1,
    expect_option_page: int = -1,
) -> Dict:
    shot = run_dir / f"{stem}.bmp"
    pair_prefix = run_dir / f"{stem}_pair"
    rep = run_dir / f"{stem}.json"

    full_args = args + [
        "--screenshot", str(shot),
        "--qa-pair-diff", str(pair_prefix),
        "--qa-report", str(rep),
    ]
    rc, stdout, stderr = run_frogger(exe_path, full_args, timeout_s=45)
    report_data = json.loads(rep.read_text(encoding="utf-8")) if rep.exists() else {}

    issues = []
    if rc != 0:
        issues.append(f"Non-zero exit code rc={rc}")
    issues.extend(validate_qa_report(report_data, expect_bgm=False, is_dark=False))

    if expect_pause_mode >= 0 and report_data.get("pause_mode") != expect_pause_mode:
        issues.append(
            f"Expected pause_mode={expect_pause_mode}, got {report_data.get('pause_mode')}"
        )
    if expect_option_page >= 0 and report_data.get("option_page") != expect_option_page:
        issues.append(
            f"Expected option_page={expect_option_page}, got {report_data.get('option_page')}"
        )

    vis = {}
    if shot.exists():
        vis = analyze_screenshot(shot, is_dark=check_fade)
        if not check_fade:
            issues.extend(vis.get("issues", []))
    else:
        issues.append("Screenshot not produced")

    fade = {}
    if check_fade and shot.exists():
        fade = check_widescreen_fade_coverage(shot)
        if not fade.get("ok"):
            issues.append(
                f"Widescreen fade edge mismatch: L={fade['left_edge_luma']} C={fade['inner_luma']} R={fade['right_edge_luma']}"
            )

    pair = {}
    f0 = Path(f"{pair_prefix}_f0.bmp")
    f1 = Path(f"{pair_prefix}_f1.bmp")
    if f0.exists() and f1.exists():
        diff_png = run_dir / f"{stem}_diff.png"
        pair = analyze_even_odd_pair(
            f0, f1, diff_out_path=diff_png,
            ignore_center_pause_text=(expect_pause_mode == 3),
        )
        if check_pair_strict and pair.get("hot_blocks", 0) > 0:
            issues.append(
                f"Stationary even/odd MRFrame_index desync (hot_blocks={pair['hot_blocks']}, max_block={pair['max_block_diff']})"
            )

    return {
        "name": name,
        "ok": len(issues) == 0,
        "rc": rc,
        "issues": issues,
        "screenshot": str(shot),
        "visual": vis,
        "fade": fade,
        "pair": pair,
        "telemetry": report_data,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Frogger (1997) Automated QA Runner")
    parser.add_argument("--mode", choices=["quick", "full"], default="quick")
    parser.add_argument("--exe", default=str(WORKSPACE_ROOT / "build" / "frogger.exe"))
    args = parser.parse_args()

    exe_path = Path(args.exe).resolve()
    gdb_path = WORKSPACE_ROOT / "third_party" / "mingw32" / "bin" / "gdb.exe"
    if not exe_path.exists():
        print(f"ERROR: Binary not found at {exe_path}", file=sys.stderr)
        return 2

    ts = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    run_dir = Path(tempfile.gettempdir()) / "frogger_qa" / f"{args.mode}_{ts}"
    run_dir.mkdir(parents=True, exist_ok=True)
    print(f"[QA] Mode={args.mode} | Output={run_dir}")

    # Clean stale crash artifacts check before starting
    pre_crashes = check_crash_artifacts(WORKSPACE_ROOT)

    maps_to_run = ALL_RETAIL_MAPS if args.mode == "full" else QUICK_RETAIL_MAPS
    restored_to_run = ALL_RESTORED_MAPS if args.mode == "full" else QUICK_RESTORED_MAPS
    map_results: List[Dict] = []
    for entry in maps_to_run:
        r = test_map(exe_path, entry, run_dir, ["--vanilla"], tag="vanilla")
        status = "PASS" if r["ok"] else f"FAIL ({'; '.join(r['issues'])})"
        print(f"  [MAP {entry.map_id:02d} {entry.code:4s} VAN] {status}")
        map_results.append(r)

    for entry in restored_to_run:
        r = test_map(exe_path, entry, run_dir, ["--restored"], tag="restored")
        status = "PASS" if r["ok"] else f"FAIL ({'; '.join(r['issues'])})"
        print(f"  [MAP {entry.map_id:02d} {entry.code:4s} RST] {status}")
        map_results.append(r)

    # Menus, Boot, Pause, Game Over, Post-Death Respawn, and Config Matrix spot checks
    menu_tests = [
        ("Boot Sequence (60f, 0 black)", "boot_60f", ["--verify-frames", "60"], False, False, -1, -1),
        ("Main Menu (60 FPS)", "menu_main", ["--smoke-test", "80", "--interp", "1"], False, False, -1, 8),
        ("Level Select (60 FPS)", "menu_levelselect", ["--level-select", "--smoke-test", "60", "--interp", "1"], False, False, -1, 11),
        ("Pause Overlay 16:9 (SUB1)", "menu_pause_16x9", ["--map", "48", "--interp", "1", "--qa-script", "pause_hold", "--smoke-test", "260"], True, True, 3, 21),
        ("Game Over Fade 16:9 (SUB1)", "menu_gameover_16x9", ["--map", "48", "--interp", "1", "--qa-script", "force_gameover", "--smoke-test", "340"], True, False, -1, 13),
        ("Post-Death Stationary Pair-Diff (VOL3)", "vol3_post_death", ["--map", "56", "--interp", "1", "--qa-script", "death_then_pause", "--smoke-test", "420"], True, True, 3, 21),
        ("Classic 4:3 Mode (ORG1)", "cfg_4x3_org1", ["--map", "24", "--4x3", "--interp", "1", "--verify-frames", "20"], False, False, -1, 21),
        ("Classic 4:3 2P Split (ORGM)", "cfg_4x3_orgm", ["--map", "29", "--4x3", "--interp", "1", "--verify-frames", "120"], False, False, -1, 21),
        ("25 Hz PAL/PC Logic (SUB1)", "cfg_25hz_sub1", ["--map", "48", "--25hz", "--interp", "1", "--verify-frames", "20"], False, False, -1, 21),
    ]
    menu_results: List[Dict] = []
    for name, stem, margs, chk_fade, chk_strict, exp_pause, exp_page in menu_tests:
        r = test_menu_or_script(
            exe_path, name, stem, margs, run_dir,
            check_fade=chk_fade, check_pair_strict=chk_strict,
            expect_pause_mode=exp_pause, expect_option_page=exp_page,
        )
        status = "PASS" if r["ok"] else f"FAIL ({'; '.join(r['issues'])})"
        print(f"  [SCREEN] {name}: {status}")
        menu_results.append(r)

    # Gameplay & 60 FPS Parity Suite
    gameplay_results: List[Dict] = []
    p_res = run_60fps_parity_check(exe_path, WORKSPACE_ROOT, run_dir)
    print(f"  [PARITY] {p_res['name']}: {'PASS' if p_res['ok'] else 'FAIL'} – {p_res['detail']}")
    gameplay_results.append(p_res)

    if gdb_path.exists():
        g1 = run_vol3_death_switch_check(exe_path, gdb_path, WORKSPACE_ROOT, run_dir)
        print(f"  [GDB]    {g1['name']}: {'PASS' if g1['ok'] else 'FAIL'} – {g1['detail']}")
        gameplay_results.append(g1)

        g2 = run_5frog_completion_check(exe_path, gdb_path, WORKSPACE_ROOT, run_dir)
        print(f"  [GDB]    {g2['name']}: {'PASS' if g2['ok'] else 'FAIL'} – {g2['detail']}")
        gameplay_results.append(g2)

    # Build visual contact sheets
    sp_items = [(f"{r['code']} {r['tag'][:3].upper()} (#{r['map_id']})", Path(r["screenshot"]), r["ok"]) for r in map_results if not r["is_mp"]]
    mp_items = [(f"{r['code']} {r['tag'][:3].upper()} (#{r['map_id']})", Path(r["screenshot"]), r["ok"]) for r in map_results if r["is_mp"]]
    menu_items = [(r["name"], Path(r["screenshot"]), r["ok"]) for r in menu_results]

    sheet_sp = build_contact_sheet(sp_items, run_dir / "sheet_sp.png", cols=5)
    sheet_mp = build_contact_sheet(mp_items, run_dir / "sheet_mp.png", cols=5)
    sheet_menus = build_contact_sheet(menu_items, run_dir / "sheet_menus.png", cols=4)

    hud_sample_codes = {"ORG1", "SUB1", "VOL3", "CAV1", "SKY1", "DES1"}
    hud_items = [(f"{r['code']} {r['tag'][:3].upper()}", Path(r["screenshot"])) for r in map_results if r["code"] in hud_sample_codes]
    sheet_hud = build_hud_crop_sheet(hud_items, run_dir / "sheet_hud_crops.png")

    post_crashes = check_crash_artifacts(WORKSPACE_ROOT)

    total_fail = (
        sum(1 for r in map_results if not r["ok"])
        + sum(1 for r in menu_results if not r["ok"])
        + sum(1 for r in gameplay_results if not r["ok"])
        + len(post_crashes)
    )

    summary = {
        "mode": args.mode,
        "run_dir": str(run_dir),
        "maps_total": len(map_results),
        "maps_passed": sum(1 for r in map_results if r["ok"]),
        "menus_total": len(menu_results),
        "menus_passed": sum(1 for r in menu_results if r["ok"]),
        "gameplay_total": len(gameplay_results),
        "gameplay_passed": sum(1 for r in gameplay_results if r["ok"]),
        "pre_crashes": pre_crashes,
        "post_crashes": post_crashes,
        "sheets": {
            "sp": str(sheet_sp) if sheet_sp else None,
            "mp": str(sheet_mp) if sheet_mp else None,
            "menus": str(sheet_menus) if sheet_menus else None,
            "hud_crops": str(sheet_hud) if sheet_hud else None,
        },
        "map_results": map_results,
        "menu_results": menu_results,
        "gameplay_results": gameplay_results,
    }
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")

    # Write concise human/AI markdown report
    lines = [
        f"# Frogger (1997) Automated QA Report – `{args.mode}`",
        "",
        f"- **Run dir:** `{run_dir}`",
        f"- **Maps:** {summary['maps_passed']}/{summary['maps_total']} passed",
        f"- **Menus & Configs:** {summary['menus_passed']}/{summary['menus_total']} passed",
        f"- **Gameplay & Parity:** {summary['gameplay_passed']}/{summary['gameplay_total']} passed",
        f"- **Crash artifacts:** {len(post_crashes)}",
        "",
        "## Contact Sheets",
        f"- SP Maps: `{summary['sheets']['sp']}`",
        f"- MP Maps: `{summary['sheets']['mp']}`",
        f"- Menus/Configs: `{summary['sheets']['menus']}`",
        f"- HUD 2x Crops: `{summary['sheets']['hud_crops']}`",
        "",
        "## Failures",
    ]
    any_fail = False
    for r in map_results:
        if not r["ok"]:
            any_fail = True
            lines.append(f"- **MAP {r['map_id']} ({r['code']})**: {'; '.join(r['issues'])} | `{r['screenshot']}`")
    for r in menu_results:
        if not r["ok"]:
            any_fail = True
            lines.append(f"- **SCREEN {r['name']}**: {'; '.join(r['issues'])} | `{r['screenshot']}`")
    for r in gameplay_results:
        if not r["ok"]:
            any_fail = True
            lines.append(f"- **GAMEPLAY {r['name']}**: {r['detail']}")
    for c in post_crashes:
        any_fail = True
        lines.append(f"- **CRASH**: {c}")
    if not any_fail:
        lines.append("- None – all automated checks passed!")

    (run_dir / "report.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"[QA] Complete: total_failures={total_fail} | Report={run_dir / 'report.md'}")
    return 0 if total_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
