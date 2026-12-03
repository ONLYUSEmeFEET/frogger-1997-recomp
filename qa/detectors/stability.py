"""Crash, heap, interpolation balance, and lightweight audio-sanity detectors."""

from pathlib import Path
from typing import Dict, List


def check_crash_artifacts(workspace_root: Path) -> List[str]:
    """Check if build/frogger.exe left any crash reports or minidumps in the workspace root."""
    issues = []
    for fname in ("frogger_crash.log", "frogger_crash.dmp"):
        p = workspace_root / fname
        if p.exists():
            snippet = ""
            if fname.endswith(".log"):
                try:
                    snippet = p.read_text(encoding="utf-8", errors="replace")[:400]
                except Exception:
                    pass
            issues.append(f"Crash artifact present: {fname} {snippet}")
    return issues


def validate_qa_report(
    report: Dict,
    expect_bgm: bool = True,
    is_dark: bool = False,
    expect_playable: bool = False,
) -> List[str]:
    """Validate runtime JSON telemetry emitted by --qa-report."""
    issues = []
    if not report:
        return ["Missing QA JSON telemetry report"]

    if report.get("black_drops", 0) > 0:
        issues.append(f"Black frame drops detected: {report.get('black_drops')}")

    min_luma = float(report.get("min_luma", 0.0))
    luma_floor = 1.5 if is_dark else 2.5
    if report.get("frames_checked", 0) > 0 and min_luma < luma_floor:
        issues.append(f"Low min_luma={min_luma:.2f} (< {luma_floor})")

    if report.get("heap_ok") is False:
        issues.append("MRCheckMem/heap check reported error")

    if report.get("interp_balanced") is False:
        issues.append("Win32Interp apply/restore imbalance detected")

    if expect_bgm and report.get("bgm_started") is False:
        issues.append("BGM failed to start (FroggerXA_IsPlaying=0)")

    if expect_playable and report.get("playable_reached") is not True:
        issues.append(
            f"Level never reached playable Frogger (game_mode={report.get('game_mode')}, "
            f"start_timer={report.get('game_start_timer')})"
        )

    # Warn if a high number of voices are leaked right before shutdown
    leaked_voices = int(report.get("active_voices_after_stop", 0))
    if leaked_voices > 0:
        issues.append(f"Leaked OpenAL voices after shutdown: {leaked_voices}")

    return issues
