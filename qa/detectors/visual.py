"""Visual bug detectors: black drops, blank/solid screens, even/odd MRFrame_index flicker,
widescreen fade coverage, HUD crops, and contact-sheet generation."""

from pathlib import Path
from typing import Dict, List, Optional, Tuple
from PIL import Image, ImageChops, ImageDraw, ImageStat


def analyze_screenshot(img_path: Path, is_dark: bool = False) -> Dict:
    """Compute basic brightness, variance, and edge-coverage metrics on a captured BMP/PNG."""
    im = Image.open(img_path).convert("RGB")
    w, h = im.size
    gray = im.convert("L")
    stat = ImageStat.Stat(gray)
    mean_luma = float(stat.mean[0])
    stddev_luma = float(stat.stddev[0])

    # Check center region vs far-left / far-right 16:9 margins (outer 10% bands)
    left_band = gray.crop((0, h // 8, max(1, w // 10), (h * 7) // 8))
    right_band = gray.crop((w - max(1, w // 10), h // 8, w, (h * 7) // 8))
    center_box = gray.crop((w // 4, h // 4, (w * 3) // 4, (h * 3) // 4))

    left_luma = float(ImageStat.Stat(left_band).mean[0])
    right_luma = float(ImageStat.Stat(right_band).mean[0])
    center_luma = float(ImageStat.Stat(center_box).mean[0])

    issues = []
    min_expected_luma = 1.5 if is_dark else 4.0
    if mean_luma < min_expected_luma:
        issues.append(f"Near-black image (mean_luma={mean_luma:.2f})")
    if stddev_luma < 2.0:
        issues.append(f"Solid/blank frame (stddev={stddev_luma:.2f})")

    return {
        "width": w,
        "height": h,
        "mean_luma": round(mean_luma, 2),
        "stddev_luma": round(stddev_luma, 2),
        "left_luma": round(left_luma, 2),
        "center_luma": round(center_luma, 2),
        "right_luma": round(right_luma, 2),
        "issues": issues,
    }


def analyze_even_odd_pair(
    f0_path: Path,
    f1_path: Path,
    diff_out_path: Optional[Path] = None,
    ignore_center_pause_text: bool = False,
) -> Dict:
    """Compare consecutive MRFrame_index 0 vs 1 screenshots to detect double-buffer flicker."""
    im0 = Image.open(f0_path).convert("RGB")
    im1 = Image.open(f1_path).convert("RGB")
    if im0.size != im1.size:
        return {"ok": False, "error": "Dimension mismatch between f0 and f1"}

    diff = ImageChops.difference(im0, im1)
    diff_gray = diff.convert("L")
    if ignore_center_pause_text:
        # Mask out the centered pulsing "PAUSED" sprite (intended retail OptionUpdateSpcores glow)
        # so the detector strictly enforces 0 hot blocks across the entire paused scene & HUD.
        w, h = diff_gray.size
        masked = diff_gray.copy()
        draw = ImageDraw.Draw(masked)
        draw.rectangle([int(w * 0.40), int(h * 0.44), int(w * 0.60), int(h * 0.60)], fill=0)
        eval_gray = masked
    else:
        eval_gray = diff_gray

    mean_diff = float(ImageStat.Stat(eval_gray).mean[0])

    # Downsample into a 32x18 grid to locate high-contrast alternating blocks
    grid = eval_gray.resize((32, 18), Image.BILINEAR)
    px = list(grid.getdata())
    max_block_diff = max(px) if px else 0
    hot_blocks = sum(1 for v in px if v >= 35)

    # Ignore normal smooth camera/water motion; flag sharp localized flicker when paused/stationary
    if diff_out_path is not None:
        # Amplify diff x4 for easy human/AI visual inspection
        amp = diff.point(lambda c: min(255, c * 4))
        amp.save(diff_out_path)

    return {
        "mean_diff": round(mean_diff, 3),
        "max_block_diff": int(max_block_diff),
        "hot_blocks": int(hot_blocks),
    }


def check_widescreen_fade_coverage(img_path: Path, max_expected_luma: float = 80.0) -> Dict:
    """Verify Pause / Game Over fade poly darkens left and right 16:9 margins (no bright sidebars)."""
    im = Image.open(img_path).convert("RGB")
    w, h = im.size
    gray = im.convert("L")
    # Compare outer 6% left/right strips to inner 20%..80% strip
    left_strip = float(ImageStat.Stat(gray.crop((4, h // 4, max(8, int(w * 0.06)), (h * 3) // 4))).mean[0])
    right_strip = float(ImageStat.Stat(gray.crop((w - max(8, int(w * 0.06)), h // 4, w - 4, (h * 3) // 4))).mean[0])
    inner_strip = float(ImageStat.Stat(gray.crop((int(w * 0.20), h // 4, int(w * 0.80), (h * 3) // 4))).mean[0])

    # Edges must not be brighter than darkened interior, and margins must actually be darkened
    edges_match = (left_strip <= inner_strip + 28.0) and (right_strip <= inner_strip + 28.0)
    darkened = (left_strip <= max_expected_luma) and (right_strip <= max_expected_luma)
    ok = edges_match and darkened
    return {
        "ok": ok,
        "left_edge_luma": round(left_strip, 2),
        "inner_luma": round(inner_strip, 2),
        "right_edge_luma": round(right_strip, 2),
    }


def build_contact_sheet(
    items: List[Tuple[str, Path, bool]],
    out_path: Path,
    cols: int = 5,
    thumb_w: int = 320,
    thumb_h: int = 180,
) -> Optional[Path]:
    """Build a labeled PNG contact sheet for AI/human visual review."""
    valid = [(label, p, ok) for (label, p, ok) in items if p and p.exists()]
    if not valid:
        return None

    rows = (len(valid) + cols - 1) // cols
    header_h = 22
    pad = 8
    cell_w = thumb_w + pad
    cell_h = thumb_h + header_h + pad
    canvas = Image.new("RGB", (cols * cell_w + pad, rows * cell_h + pad), (18, 22, 28))
    draw = ImageDraw.Draw(canvas)

    for idx, (label, path, ok) in enumerate(valid):
        r = idx // cols
        c = idx % cols
        x = pad + c * cell_w
        y = pad + r * cell_h
        border_col = (46, 170, 88) if ok else (220, 60, 60)
        draw.rectangle([x - 2, y - 2, x + thumb_w + 1, y + header_h + thumb_h + 1], outline=border_col, width=2)
        draw.rectangle([x, y, x + thumb_w, y + header_h], fill=(28, 34, 44))
        draw.text((x + 6, y + 4), label[:38], fill=(240, 240, 240) if ok else (255, 130, 130))
        try:
            im = Image.open(path).convert("RGB").resize((thumb_w, thumb_h), Image.BILINEAR)
            canvas.paste(im, (x, y + header_h))
        except Exception:
            draw.text((x + 10, y + header_h + 20), "IMAGE READ ERROR", fill=(255, 80, 80))

    canvas.save(out_path)
    return out_path


def build_hud_crop_sheet(items: List[Tuple[str, Path]], out_path: Path) -> Optional[Path]:
    """Generate zoomed 2x crops of top-right Score/HUD and bottom-center Timer/Lives to spot UV edge boxes."""
    valid = [(label, p) for (label, p) in items if p and p.exists()]
    if not valid:
        return None

    row_h = 150
    canvas_w = 960
    canvas = Image.new("RGB", (canvas_w, len(valid) * row_h + 10), (14, 18, 24))
    draw = ImageDraw.Draw(canvas)

    for idx, (label, path) in enumerate(valid):
        y = 5 + idx * row_h
        im = Image.open(path).convert("RGB")
        w, h = im.size
        # Top-right score/HUD crop + bottom-center timer/frog-lives crop
        tr = im.crop((int(w * 0.72), 0, w, int(h * 0.22))).resize((420, 120), Image.NEAREST)
        bc = im.crop((int(w * 0.30), int(h * 0.78), int(w * 0.75), h)).resize((460, 120), Image.NEAREST)
        draw.text((10, y + 2), f"{label}  [Top-Right Score/HUD | Bottom Timer/Lives 2x]", fill=(245, 220, 110))
        canvas.paste(tr, (10, y + 20))
        canvas.paste(bc, (450, y + 20))

    canvas.save(out_path)
    return out_path
