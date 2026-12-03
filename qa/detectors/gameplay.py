"""Gameplay, 60 FPS parity, death/respawn, and checkpoint lifecycle detectors using gdb and QA probes."""

import json
import os
import re
import subprocess
from pathlib import Path
from typing import Dict, List


def run_gdb_check(
    exe_path: Path,
    gdb_path: Path,
    workspace_root: Path,
    gdb_script_text: str,
    args: List[str],
    script_path: Path,
    timeout_s: int = 90,
) -> Dict:
    """Execute a headless batch gdb script against build/frogger.exe and return stdout/stderr/exit."""
    script_path.write_text(gdb_script_text, encoding="utf-8")
    env = os.environ.copy()
    mingw_bin = str(workspace_root / "third_party" / "mingw32" / "bin")
    env["PATH"] = mingw_bin + os.pathsep + env.get("PATH", "")

    cmd = [str(gdb_path), "-batch", "-x", str(script_path), "--args", str(exe_path)] + args
    try:
        proc = subprocess.run(
            cmd,
            cwd=str(workspace_root),
            env=env,
            capture_output=True,
            text=True,
            timeout=timeout_s,
        )
        return {
            "returncode": proc.returncode,
            "stdout": proc.stdout,
            "stderr": proc.stderr,
            "timed_out": False,
        }
    except subprocess.TimeoutExpired as exc:
        return {
            "returncode": -1,
            "stdout": (exc.stdout or ""),
            "stderr": (exc.stderr or ""),
            "timed_out": True,
        }


def run_5frog_completion_check(exe_path: Path, gdb_path: Path, workspace_root: Path, run_dir: Path) -> Dict:
    """Verify full 5-frog checkpoint collection, mid-level death/respawn, and Level Complete at 60 FPS on CAV1."""
    del gdb_path  # Runs natively at full 60 FPS speed via dormant --qa-script five_frog_complete
    rep = run_dir / "check_5frog.json"
    shot = run_dir / "check_5frog_complete.bmp"
    # Isolate at 60 FPS + standard 1.40x zoom so local user frogger.ini tweaks never affect timing
    qa_ini = run_dir / "check_5frog_60fps.ini"
    src_ini = workspace_root / "frogger.ini"
    ini_txt = src_ini.read_text(encoding="utf-8", errors="replace") if src_ini.exists() else ""
    if "target_render_fps" in ini_txt:
        ini_txt = re.sub(r"target_render_fps\s*=\s*\d+", "target_render_fps = 60", ini_txt)
    else:
        ini_txt += "\n[Gameplay]\ntarget_render_fps = 60\n"
    if "camera_distance_scale" in ini_txt:
        ini_txt = re.sub(r"camera_distance_scale\s*=\s*[0-9.]+", "camera_distance_scale = 1.40", ini_txt)
    qa_ini.write_text(ini_txt, encoding="utf-8")

    cmd = [
        str(exe_path),
        "--ini", str(qa_ini),
        "--map", "0",
        "--interp", "1",
        "--qa-script", "five_frog_complete",
        "--smoke-test", "1800",
        "--screenshot", str(shot),
        "--qa-report", str(rep),
    ]
    try:
        proc = subprocess.run(cmd, cwd=str(workspace_root), capture_output=True, text=True, timeout=60)
        data = json.loads(rep.read_text(encoding="utf-8")) if rep.exists() else {}
    except Exception as exc:
        return {
            "name": "5-Frog + Death/Respawn + Level Complete (CAV1, 60 FPS)",
            "ok": False,
            "detail": f"Runner error: {exc}",
        }
    ck = int(data.get("checkpoints", 0))
    score = int(data.get("score", 0))
    lives = int(data.get("lives", 0))
    page = int(data.get("option_page", -1))
    interp_ok = bool(data.get("interp_balanced", False))
    # Page 22 = OPTIONS_PAGE_LEVEL_COMPLETE (or 16 = HIGH_SCORE_INPUT if auto-advanced)
    reached_complete = page in (16, 22)
    ok = (proc.returncode == 0) and (ck == 0x1F) and (score > 0) and (lives == 2) and reached_complete and interp_ok
    return {
        "name": "5-Frog + Death/Respawn + Level Complete (CAV1, 60 FPS)",
        "ok": ok,
        "checkpoints": hex(ck),
        "score": score,
        "detail": f"rc={proc.returncode}, Checkpoints=0x{ck:x}, Score={score}, Lives={lives}, option_page={page}, interp_balanced={interp_ok}",
    }


def run_vol3_death_switch_check(exe_path: Path, gdb_path: Path, workspace_root: Path, run_dir: Path) -> Dict:
    """Verify Volcano 3 animated switches stay UV/CLUT/TPage-synced across both MRFrame_index buffers after death at 60 FPS."""
    gdb_script = r"""
set pagination off
set confirm off
b GameMainloop
set $f = 0
set $killed = 0
set $respawn_f = 0
commands
silent
set $f = $f + 1
if $killed == 0 && Game_mode == 10 && Game_hud_script == 0 && Game_start_timer == 0
  set Frogs[0].fr_lives = 3
  call FrogKill(&Frogs[0], 0, 0)
  set $killed = 1
end
if $killed == 1 && Frogs[0].fr_lives < 3
  set $killed = 2
end
if $killed == 2 && Game_mode == 10 && Game_hud_script == 0 && Game_start_timer == 0 && (Frogs[0].fr_flags & 1)
  set $killed = 3
  set $respawn_f = $f + 20
end
if ($killed == 3 && $f >= $respawn_f) || $f >= 900
  set $packed = (unsigned int)FroggerWin32_QACheckAnimPolySync(Game_viewport0, 0, 0)
  set $tot = ($packed >> 16) & 0xffff
  set $bad = $packed & 0xffff
  printf "QA_VOL3_SWITCHES killed=%d total=%u bad=%u\n", $killed, $tot, $bad
  kill
  quit
end
continue
end
run
printf "QA_VOL3_UNEXPECTED_STOP\n"
bt 8
quit
"""
    res = run_gdb_check(
        exe_path,
        gdb_path,
        workspace_root,
        gdb_script,
        ["--map", "56", "--interp", "1"],
        run_dir / "check_vol3_switches.gdb",
        timeout_s=75,
    )
    out = res["stdout"]
    m = re.search(r"QA_VOL3_SWITCHES killed=(\d+) total=(\d+) bad=(\d+)", out)
    if not m or "QA_VOL3_UNEXPECTED_STOP" in out or res["timed_out"]:
        return {
            "name": "Volcano 3 Post-Death Animated Switch Sync (60 FPS)",
            "ok": False,
            "detail": f"Check failed/timed out (rc={res['returncode']})",
            "log_tail": out[-1000:],
        }
    killed = int(m.group(1))
    tot = int(m.group(2))
    bad = int(m.group(3))
    return {
        "name": "Volcano 3 Post-Death Animated Switch Sync (60 FPS)",
        "ok": (killed == 3 and tot > 0 and bad == 0),
        "detail": f"Post-death respawn stage={killed}, checked {tot} animated polys across both MRFrame_index buffers, bad={bad}",
    }


def run_60fps_parity_check(exe_path: Path, workspace_root: Path, run_dir: Path) -> Dict:
    """Compare 30 FPS (--interp 0) vs 60 FPS (--interp 1) logic tick parity over identical 2-second runs."""
    results = {}
    for label, interp in [("30fps", "0"), ("60fps", "1")]:
        rep = run_dir / f"parity_{label}.json"
        cmd = [
            str(exe_path),
            "--map", "24",
            "--interp", interp,
            "--qa-duration-ms", "2000",
            "--qa-report", str(rep),
        ]
        try:
            proc = subprocess.run(cmd, cwd=str(workspace_root), capture_output=True, text=True, timeout=30)
            data = json.loads(rep.read_text(encoding="utf-8")) if rep.exists() else {}
            results[label] = {"rc": proc.returncode, "data": data}
        except Exception as exc:
            results[label] = {"rc": -1, "error": str(exc), "data": {}}

    t30 = results["30fps"]["data"].get("logic_ticks", 0)
    t60 = results["60fps"]["data"].get("logic_ticks", 0)
    r60 = results["60fps"]["data"].get("frames_rendered", 0)
    rc_ok = results["30fps"]["rc"] == 0 and results["60fps"]["rc"] == 0
    # Over 2000ms at 30 Hz logic, both should step ~55..65 logic ticks, while 60 FPS renders ~1.6x..2.2x more frames
    ratio = (t60 / float(t30)) if t30 > 0 else 0.0
    ok = rc_ok and t30 >= 40 and (0.85 <= ratio <= 1.15) and (r60 > t60)
    return {
        "name": "30 FPS vs 60 FPS Logic-Tick & Timer Parity (ORG1, 2.0s)",
        "ok": ok,
        "detail": f"30fps logic_ticks={t30}, 60fps logic_ticks={t60} (ratio={ratio:.2f}), 60fps render_frames={r60}",
    }
