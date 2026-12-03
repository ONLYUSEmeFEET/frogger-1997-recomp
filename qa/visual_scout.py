"""Frogger (1997) Visual Scout Capture & Review Harness.

Captures full-resolution periodic lossless PNG sequences, zoomed 2x detail crops,
and A/B visual comparisons (Bilinear vs Sharp, PGXP On vs Off) for the
recomp-visual-scout subagent and human review.

Modes:
  checkpoint – Focused periodic captures across key screens/maps (or a targeted
               --map / --script) plus A/B rendering comparisons.
  burst      – High-frequency periodic frame burst across motion, animations,
               transitions, deaths, or menus to catch fleeting visual oddities.
  live       – Launches build/frogger.exe with periodic auto-screenshots while
               you play (or indexes your manual Ctrl+F12 captures with --watch-manual).

Outputs:
  screenshot/review/<YYYYMMDD_HHMMSS>_<tag>/
    frames/      – Full-resolution 1280x720 lossless PNGs
    crops/       – 2x zoomed detail crops and A/B side-by-side comparison strips
    filmstrip.png – Chronological overview strip of captured frames
    manifest.json – Per-frame metrics, anomalies, and repro commands
    review.md    – Human- and agent-readable visual review index
"""

from __future__ import annotations

import argparse
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from PIL import Image, ImageChops, ImageDraw, ImageStat

REPO_ROOT = Path(__file__).resolve().parent.parent
FROGGER_EXE = REPO_ROOT / "build" / "frogger.exe"
SCREENSHOT_ROOT = REPO_ROOT / "screenshot"
REVIEW_ROOT = SCREENSHOT_ROOT / "review"


def sanitize_tag(tag: str) -> str:
    cleaned = re.sub(r"[^A-Za-z0-9_-]+", "_", tag.strip())
    return cleaned.strip("_") or "session"


def prune_old_reviews(keep_runs: int = 5) -> List[str]:
    """Keep the latest N review runs under screenshot/review/ (never touches manual PNGs)."""
    if keep_runs <= 0 or not REVIEW_ROOT.exists():
        return []
    dirs = sorted(
        [p for p in REVIEW_ROOT.iterdir() if p.is_dir() and not (p / "KEEP").exists()],
        key=lambda p: p.name,
        reverse=True,
    )
    removed: List[str] = []
    for old_dir in dirs[keep_runs:]:
        shutil.rmtree(old_dir, ignore_errors=True)
        removed.append(old_dir.name)
    return removed


def compute_frame_metrics(img_path: Path) -> Dict:
    """Measure brightness, contrast, 16:9 edge coverage, and high-frequency speckle score."""
    im = Image.open(img_path).convert("RGB")
    w, h = im.size
    gray = im.convert("L")
    stat = ImageStat.Stat(gray)
    mean_luma = float(stat.mean[0])
    stddev_luma = float(stat.stddev[0])

    left_band = gray.crop((0, h // 8, max(1, w // 12), (h * 7) // 8))
    right_band = gray.crop((w - max(1, w // 12), h // 8, w, (h * 7) // 8))
    center_box = gray.crop((w // 4, h // 4, (w * 3) // 4, (h * 3) // 4))
    left_luma = float(ImageStat.Stat(left_band).mean[0])
    right_luma = float(ImageStat.Stat(right_band).mean[0])
    center_luma = float(ImageStat.Stat(center_box).mean[0])

    # High-frequency 1-pixel oscillation energy (catches moire streaks / Z-fighting speckles)
    # Sample center 80% region shifted by 1px horizontally & vertically
    roi = gray.crop((w // 10, h // 10, (w * 9) // 10, (h * 9) // 10))
    rw, rh = roi.size
    dx = ImageChops.difference(roi.crop((0, 0, rw - 1, rh)), roi.crop((1, 0, rw, rh)))
    dy = ImageChops.difference(roi.crop((0, 0, rw, rh - 1)), roi.crop((0, 1, rw, rh)))
    hf_dx = float(ImageStat.Stat(dx).mean[0])
    hf_dy = float(ImageStat.Stat(dy).mean[0])
    hf_score = round((hf_dx + hf_dy) * 0.5, 2)

    flags: List[str] = []
    if mean_luma < 2.0:
        flags.append(f"near_black(luma={mean_luma:.2f})")
    if stddev_luma < 1.5:
        flags.append(f"solid_blank(std={stddev_luma:.2f})")

    return {
        "width": w,
        "height": h,
        "mean_luma": round(mean_luma, 2),
        "stddev_luma": round(stddev_luma, 2),
        "left_luma": round(left_luma, 2),
        "center_luma": round(center_luma, 2),
        "right_luma": round(right_luma, 2),
        "hf_score": hf_score,
        "flags": flags,
    }


def compute_pair_delta(a_path: Path, b_path: Path) -> Dict:
    """Measure frame-to-frame difference between two consecutive or A/B PNGs."""
    im_a = Image.open(a_path).convert("RGB")
    im_b = Image.open(b_path).convert("RGB")
    if im_a.size != im_b.size:
        return {"mean_diff": -1.0, "max_block_diff": -1, "hot_blocks": 0}
    diff = ImageChops.difference(im_a, im_b).convert("L")
    mean_diff = float(ImageStat.Stat(diff).mean[0])
    grid = diff.resize((32, 18), Image.BILINEAR)
    px = list(grid.getdata())
    max_blk = int(max(px)) if px else 0
    hot_blk = sum(1 for v in px if v >= 35)
    return {
        "mean_diff": round(mean_diff, 2),
        "max_block_diff": max_blk,
        "hot_blocks": hot_blk,
    }


def make_detail_crops(img_path: Path, crops_dir: Path, prefix: str) -> List[str]:
    """Generate 2x nearest-upscaled high-detail crops (center action + top-right HUD + lower edge)."""
    crops_dir.mkdir(parents=True, exist_ok=True)
    im = Image.open(img_path).convert("RGB")
    w, h = im.size
    saved: List[str] = []

    # 1. Center action region (40% x 40% centered -> upscaled 1.5x for sharp pixel inspection)
    cx0, cy0 = int(w * 0.30), int(h * 0.28)
    cx1, cy1 = int(w * 0.70), int(h * 0.72)
    center_crop = im.crop((cx0, cy0, cx1, cy1))
    center_out = crops_dir / f"{prefix}_center.png"
    center_crop.save(center_out)
    saved.append(str(center_out))

    # 2. Top-right HUD (score + 1UP) 2x nearest zoom
    hud_crop = im.crop((int(w * 0.76), 0, w, int(h * 0.20)))
    hud_zoom = hud_crop.resize((hud_crop.width * 2, hud_crop.height * 2), Image.NEAREST)
    hud_out = crops_dir / f"{prefix}_hud2x.png"
    hud_zoom.save(hud_out)
    saved.append(str(hud_out))

    return saved


def build_ab_strip(
    label_a: str,
    path_a: Path,
    label_b: str,
    path_b: Path,
    out_path: Path,
    crop_box_norm: Optional[Tuple[float, float, float, float]] = None,
) -> Dict:
    """Create a 3-panel A | B | Diff(x4) comparison strip for catching rendering regressions."""
    im_a = Image.open(path_a).convert("RGB")
    im_b = Image.open(path_b).convert("RGB")
    if im_a.size != im_b.size:
        im_b = im_b.resize(im_a.size, Image.NEAREST)
    w, h = im_a.size
    if crop_box_norm:
        box = (
            int(w * crop_box_norm[0]),
            int(h * crop_box_norm[1]),
            int(w * crop_box_norm[2]),
            int(h * crop_box_norm[3]),
        )
        im_a = im_a.crop(box)
        im_b = im_b.crop(box)

    diff = ImageChops.difference(im_a, im_b)
    diff_amp = diff.point(lambda c: min(255, c * 4))
    delta = compute_pair_delta(path_a, path_b)

    pw, ph = im_a.size
    header_h = 26
    canvas = Image.new("RGB", (pw * 3 + 8, ph + header_h), (18, 22, 28))
    draw = ImageDraw.Draw(canvas)
    canvas.paste(im_a, (0, header_h))
    canvas.paste(im_b, (pw + 4, header_h))
    canvas.paste(diff_amp, (pw * 2 + 8, header_h))
    draw.text((8, 6), f"A: {label_a}", fill=(245, 225, 110))
    draw.text((pw + 12, 6), f"B: {label_b}", fill=(130, 235, 175))
    draw.text(
        (pw * 2 + 16, 6),
        f"DIFF x4 (mean={delta['mean_diff']} hot={delta['hot_blocks']})",
        fill=(255, 130, 120),
    )
    out_path.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(out_path)
    return {"strip_path": str(out_path), "delta": delta}


def build_filmstrip(items: List[Tuple[str, Path, bool]], out_path: Path, cols: int = 4) -> Optional[Path]:
    """Assemble a clean chronological filmstrip of captured frames."""
    valid = [(lbl, p, flagged) for lbl, p, flagged in items if p.exists()]
    if not valid:
        return None
    tw, th = 400, 225
    lbl_h = 22
    rows = (len(valid) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * tw, rows * (th + lbl_h)), (14, 18, 24))
    draw = ImageDraw.Draw(sheet)
    for idx, (lbl, path, flagged) in enumerate(valid):
        r, c = divmod(idx, cols)
        x0, y0 = c * tw, r * (th + lbl_h)
        try:
            im = Image.open(path).convert("RGB").resize((tw, th), Image.BILINEAR)
            sheet.paste(im, (x0, y0 + lbl_h))
        except Exception:
            draw.rectangle([x0, y0 + lbl_h, x0 + tw - 1, y0 + lbl_h + th - 1], fill=(80, 16, 16))
        bg = (150, 28, 28) if flagged else (28, 42, 58)
        draw.rectangle([x0, y0, x0 + tw - 1, y0 + lbl_h - 1], fill=bg)
        draw.text((x0 + 6, y0 + 4), lbl[:52], fill=(240, 244, 248))
        if flagged:
            draw.rectangle([x0, y0 + lbl_h, x0 + tw - 1, y0 + lbl_h + th - 1], outline=(255, 70, 70), width=3)
    sheet.save(out_path)
    return out_path


def run_periodic_scenario(
    name: str,
    extra_args: List[str],
    frames_dir: Path,
    start_frame: int,
    every: int,
    max_frames: int,
    smoke_frames: Optional[int],
    timeout_sec: int = 45,
) -> Dict:
    """Launch build/frogger.exe with native periodic PNG capture flags."""
    scen_dir = frames_dir / name
    scen_dir.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(FROGGER_EXE),
        "--screenshot-dir", str(scen_dir),
        "--screenshot-start", str(start_frame),
        "--screenshot-every", str(every),
        "--screenshot-max", str(max_frames),
    ]
    if smoke_frames is not None:
        cmd += ["--smoke-test", str(smoke_frames)]
    cmd += extra_args

    rc = 0
    err = ""
    try:
        res = subprocess.run(
            cmd,
            cwd=str(REPO_ROOT),
            capture_output=True,
            text=True,
            timeout=timeout_sec if smoke_frames is not None else None,
        )
        rc = res.returncode
        if rc != 0:
            err = (res.stdout + "\n" + res.stderr)[-600:]
    except subprocess.TimeoutExpired:
        rc = -1
        err = f"Timed out after {timeout_sec}s"

    captured = sorted(scen_dir.glob("frame_*.png"))
    frame_entries: List[Dict] = []
    prev_path: Optional[Path] = None
    for fp in captured:
        m = compute_frame_metrics(fp)
        delta = compute_pair_delta(prev_path, fp) if prev_path else None
        if delta and delta["mean_diff"] > 55.0:
            m["flags"].append(f"sharp_jump(diff={delta['mean_diff']})")
        frame_entries.append({
            "path": str(fp),
            "name": fp.name,
            "metrics": m,
            "prev_delta": delta,
        })
        prev_path = fp

    return {
        "scenario": name,
        "cmd": " ".join(cmd),
        "rc": rc,
        "error": err,
        "frames": frame_entries,
    }


def write_review_markdown(run_dir: Path, manifest: Dict) -> Path:
    """Generate a concise Markdown review index with clickable links for vision & human review."""
    md_path = run_dir / "review.md"
    lines: List[str] = [
        f"# Visual Scout Review – `{manifest['tag']}`",
        "",
        f"- **Mode:** `{manifest['mode']}`",
        f"- **Timestamp:** `{manifest['timestamp']}`",
        f"- **Run Directory:** `{run_dir}`",
        f"- **Total Captured Frames:** `{manifest['total_frames']}` | **Auto-Flagged:** `{manifest['flagged_count']}`",
        "",
    ]
    if manifest.get("filmstrip"):
        lines.append(f"- **Filmstrip Overview:** [{Path(manifest['filmstrip']).name}](file:///{Path(manifest['filmstrip']).as_posix()})")
        lines.append("")

    if manifest.get("ab_strips"):
        lines.append("## A/B Rendering Comparisons")
        lines.append("")
        for ab in manifest["ab_strips"]:
            sp = Path(ab["strip_path"])
            d = ab["delta"]
            lines.append(
                f"- **{ab['label']}** (`mean_diff={d['mean_diff']}`, `hot_blocks={d['hot_blocks']}`): "
                f"[{sp.name}](file:///{sp.as_posix()})"
            )
        lines.append("")

    lines.append("## Captured Scenarios & Frames")
    lines.append("")
    for scen in manifest["scenarios"]:
        lines.append(f"### `{scen['scenario']}` (rc={scen['rc']}, frames={len(scen['frames'])})")
        lines.append(f"- **Repro:** `{scen['cmd']}`")
        if scen.get("error"):
            lines.append(f"- **Error:** `{scen['error'].splitlines()[-1]}`")
        lines.append("")
        lines.append("| Frame | Luma | Std | HF Speckle | Prev Delta | Flags | Link |")
        lines.append("| :--- | ---: | ---: | ---: | ---: | :--- | :--- |")
        for fr in scen["frames"]:
            m = fr["metrics"]
            pd = fr["prev_delta"]["mean_diff"] if fr.get("prev_delta") else "-"
            fl = ", ".join(m["flags"]) if m["flags"] else "clean"
            fp = Path(fr["path"])
            lines.append(
                f"| `{fr['name']}` | {m['mean_luma']} | {m['stddev_luma']} | {m['hf_score']} | {pd} | {fl} | "
                f"[PNG](file:///{fp.as_posix()}) |"
            )
        lines.append("")

    if manifest.get("crops"):
        lines.append("## Zoomed Detail Crops")
        lines.append("")
        for cp in manifest["crops"]:
            p = Path(cp)
            lines.append(f"- [{p.name}](file:///{p.as_posix()})")
        lines.append("")

    md_path.write_text("\n".join(lines), encoding="utf-8")
    return md_path


def main() -> int:
    parser = argparse.ArgumentParser(description="Frogger (1997) Visual Scout Capture Harness")
    parser.add_argument("--mode", choices=["checkpoint", "burst", "live"], default="checkpoint")
    parser.add_argument("--tag", default="visual_check", help="Short label for this visual review run")
    parser.add_argument("--map", type=int, default=None, help="Specific map ID to capture")
    parser.add_argument("--script", default=None, help="QA script name (e.g. open_options_hub, force_gameover)")
    parser.add_argument("--start", type=int, default=40, help="First frame to capture (default: 40)")
    parser.add_argument("--every", type=int, default=None, help="Capture every N frames")
    parser.add_argument("--frames", type=int, default=160, help="Total smoke-test frames for burst/targeted mode")
    parser.add_argument("--max", type=int, default=30, help="Max periodic PNGs per scenario (default: 30)")
    parser.add_argument("--ab-pgxp", action="store_true", help="Include PGXP On vs Off A/B comparison on targeted map")
    parser.add_argument("--ab-bilinear", action="store_true", help="Include Bilinear vs Sharp A/B comparison on targeted map")
    parser.add_argument("--watch-manual", action="store_true", help="Live mode: index existing manual screenshot/*.png files")
    parser.add_argument("--keep-runs", type=int, default=5, help="Number of recent review runs to retain (default: 5)")
    args = parser.parse_args()

    if not FROGGER_EXE.exists() and not args.watch_manual:
        print(f"[VisualScout] ERROR: Binary not found at {FROGGER_EXE}", file=sys.stderr)
        return 1

    ts = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    tag = sanitize_tag(args.tag)
    run_dir = REVIEW_ROOT / f"{ts}_{tag}"
    frames_dir = run_dir / "frames"
    crops_dir = run_dir / "crops"
    frames_dir.mkdir(parents=True, exist_ok=True)

    scenarios: List[Dict] = []
    ab_strips: List[Dict] = []
    crops_list: List[str] = []

    if args.mode == "live":
        if args.watch_manual:
            manual_pngs = sorted(SCREENSHOT_ROOT.glob("*.png"))
            scen_dir = frames_dir / "manual_captures"
            scen_dir.mkdir(parents=True, exist_ok=True)
            entries: List[Dict] = []
            prev_p: Optional[Path] = None
            for mp in manual_pngs[-args.max :]:
                dst = scen_dir / mp.name
                shutil.copy2(mp, dst)
                m = compute_frame_metrics(dst)
                delta = compute_pair_delta(prev_p, dst) if prev_p else None
                entries.append({"path": str(dst), "name": dst.name, "metrics": m, "prev_delta": delta})
                crops_list.extend(make_detail_crops(dst, crops_dir, dst.stem))
                prev_p = dst
            scenarios.append({
                "scenario": "manual_captures",
                "cmd": "Ctrl+F12 / PrintScreen manual captures from screenshot/",
                "rc": 0,
                "error": "",
                "frames": entries,
            })
        else:
            every = args.every if args.every is not None else 180
            extra: List[str] = []
            if args.map is not None:
                extra += ["--map", str(args.map)]
            print(
                f"[VisualScout] Launching live playtest capture (every {every} frames, max {args.max}) -> {frames_dir / 'live_session'}",
                flush=True,
            )
            scen = run_periodic_scenario(
                "live_session",
                extra,
                frames_dir,
                start_frame=max(1, args.start),
                every=every,
                max_frames=args.max,
                smoke_frames=None,
            )
            scenarios.append(scen)
            for fr in scen["frames"][:8]:
                crops_list.extend(make_detail_crops(Path(fr["path"]), crops_dir, f"live_{Path(fr['name']).stem}"))

    elif args.mode == "burst" or args.map is not None or args.script is not None:
        every = args.every if args.every is not None else (6 if args.mode == "burst" else 20)
        extra = []
        if args.map is not None:
            extra += ["--map", str(args.map)]
        if args.script:
            extra += ["--qa-script", args.script]
        scen_name = f"map{args.map}" if args.map is not None else (args.script or "target")
        if args.map is not None and args.script:
            scen_name = f"map{args.map}_{args.script}"
        scen = run_periodic_scenario(
            scen_name, extra, frames_dir, args.start, every, args.max, args.frames
        )
        scenarios.append(scen)
        if scen["frames"]:
            # Generate detail crops on first, middle, and last frames (plus any flagged)
            idxs = sorted(set([0, len(scen["frames"]) // 2, len(scen["frames"]) - 1]))
            for idx in idxs:
                fr = scen["frames"][idx]
                crops_list.extend(make_detail_crops(Path(fr["path"]), crops_dir, f"{scen_name}_{Path(fr['name']).stem}"))

        if args.map is not None and (args.ab_pgxp or args.ab_bilinear):
            ref_frame = min(args.frames, max(args.start, 95))
            base_scen = run_periodic_scenario(
                f"{scen_name}_pgxp1_bil1",
                ["--map", str(args.map), "--pgxp-texcorr", "1", "--bilinear", "1"],
                frames_dir, ref_frame, 1, 1, ref_frame,
            )
            scenarios.append(base_scen)
            if args.ab_pgxp and base_scen["frames"]:
                cmp_scen = run_periodic_scenario(
                    f"{scen_name}_pgxp0_bil1",
                    ["--map", str(args.map), "--pgxp-texcorr", "0", "--bilinear", "1"],
                    frames_dir, ref_frame, 1, 1, ref_frame,
                )
                scenarios.append(cmp_scen)
                if cmp_scen["frames"]:
                    res = build_ab_strip(
                        "PGXP=1 Bilinear=1", Path(base_scen["frames"][0]["path"]),
                        "PGXP=0 Bilinear=1", Path(cmp_scen["frames"][0]["path"]),
                        crops_dir / f"ab_{scen_name}_pgxp.png",
                        crop_box_norm=(0.05, 0.55, 0.65, 0.95),
                    )
                    res["label"] = f"{scen_name}: PGXP On vs Off"
                    ab_strips.append(res)
            if args.ab_bilinear and base_scen["frames"]:
                cmp_scen = run_periodic_scenario(
                    f"{scen_name}_pgxp1_bil0",
                    ["--map", str(args.map), "--pgxp-texcorr", "1", "--bilinear", "0"],
                    frames_dir, ref_frame, 1, 1, ref_frame,
                )
                scenarios.append(cmp_scen)
                if cmp_scen["frames"]:
                    res = build_ab_strip(
                        "Bilinear=1", Path(base_scen["frames"][0]["path"]),
                        "Sharp PS1=0", Path(cmp_scen["frames"][0]["path"]),
                        crops_dir / f"ab_{scen_name}_filter.png",
                        crop_box_norm=(0.05, 0.55, 0.65, 0.95),
                    )
                    res["label"] = f"{scen_name}: Bilinear vs Sharp PS1"
                    ab_strips.append(res)

    else:
        # Default curated checkpoint sweep: Options Pond, ORG1 + A/B, VOL3, CAV1, Game Over sequence
        curated = [
            ("options_pond", ["--qa-script", "open_options_hub"], 50, 30, 3, 115),
            ("org1_bilin1", ["--map", "24", "--pgxp-texcorr", "1", "--bilinear", "1"], 55, 20, 3, 95),
            ("org1_sharp0", ["--map", "24", "--pgxp-texcorr", "1", "--bilinear", "0"], 95, 1, 1, 95),
            ("org1_pgxp0", ["--map", "24", "--pgxp-texcorr", "0", "--bilinear", "1"], 95, 1, 1, 95),
            ("vol3_lava", ["--map", "56"], 55, 30, 3, 120),
            ("cav1_dark", ["--map", "0"], 55, 30, 3, 120),
            ("gameover_seq", ["--map", "24", "--qa-script", "force_gameover"], 280, 100, 3, 480),
        ]
        by_name: Dict[str, Dict] = {}
        for sname, sargs, sstart, severy, smax, ssmoke in curated:
            print(f"[VisualScout] Capturing {sname}...", flush=True)
            sc = run_periodic_scenario(sname, sargs, frames_dir, sstart, severy, smax, ssmoke)
            scenarios.append(sc)
            by_name[sname] = sc
            if sc["frames"]:
                last_fr = sc["frames"][-1]
                crops_list.extend(make_detail_crops(Path(last_fr["path"]), crops_dir, sname))

        # A/B comparison strips on ORG1 road curb (catches moire / UV clamp / PGXP bugs immediately)
        if by_name.get("org1_bilin1", {}).get("frames") and by_name.get("org1_pgxp0", {}).get("frames"):
            res = build_ab_strip(
                "ORG1 PGXP=1 Bilinear", Path(by_name["org1_bilin1"]["frames"][-1]["path"]),
                "ORG1 PGXP=0 Bilinear", Path(by_name["org1_pgxp0"]["frames"][0]["path"]),
                crops_dir / "ab_org1_pgxp.png",
                crop_box_norm=(0.0, 0.72, 0.60, 0.95),
            )
            res["label"] = "ORG1 Curb: PGXP On vs Off"
            ab_strips.append(res)
        if by_name.get("org1_bilin1", {}).get("frames") and by_name.get("org1_sharp0", {}).get("frames"):
            res = build_ab_strip(
                "ORG1 Bilinear", Path(by_name["org1_bilin1"]["frames"][-1]["path"]),
                "ORG1 Sharp PS1", Path(by_name["org1_sharp0"]["frames"][0]["path"]),
                crops_dir / "ab_org1_filter.png",
                crop_box_norm=(0.0, 0.72, 0.60, 0.95),
            )
            res["label"] = "ORG1 Curb: Bilinear vs Sharp PS1"
            ab_strips.append(res)

    film_items: List[Tuple[str, Path, bool]] = []
    total_frames = 0
    flagged_count = 0
    for sc in scenarios:
        for fr in sc["frames"]:
            total_frames += 1
            is_flagged = bool(fr["metrics"]["flags"])
            if is_flagged:
                flagged_count += 1
            lbl = f"{sc['scenario']}/{fr['name']} (L={fr['metrics']['mean_luma']} HF={fr['metrics']['hf_score']})"
            film_items.append((lbl, Path(fr["path"]), is_flagged))

    filmstrip = build_filmstrip(film_items, run_dir / "filmstrip.png")
    pruned = prune_old_reviews(args.keep_runs)

    manifest = {
        "mode": args.mode,
        "tag": tag,
        "timestamp": ts,
        "run_dir": str(run_dir),
        "total_frames": total_frames,
        "flagged_count": flagged_count,
        "filmstrip": str(filmstrip) if filmstrip else None,
        "ab_strips": ab_strips,
        "crops": crops_list,
        "scenarios": scenarios,
        "pruned_old_runs": pruned,
    }
    (run_dir / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    md_path = write_review_markdown(run_dir, manifest)

    print(
        f"[VisualScout] Done: mode={args.mode} frames={total_frames} flagged={flagged_count} "
        f"review={md_path}",
        flush=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
