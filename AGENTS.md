# Frogger (1997) Native Recomp – Project Rules

These rules apply to all C/C++, PsyCross, Win32, asset, and networking work in `frogger-1997-recomp`.

## 1. Read Ground Truth First
- Before proposing or writing any gameplay, rendering, input, UI, asset, or networking change, read the relevant source files in `src/game/`, `src/api/`, `src/win32/`, and `third_party/PsyCross/`.
- Never guess struct layouts, global names, PS1/PC resource IDs, `MRInput` bitmasks, `MRFrame_index` double-buffering behavior, or original retail behavior – verify them directly from source code or read-only inspection of the disc images in `resources/`.
- Never modify any file inside `resources/` (strictly read-only archive).
- Keep shipped `frogger.ini` default as **Vanilla (`content_mode = 0`)**.
- Explicitly separate **confirmed facts** from **hypotheses** to verify in `build/frogger.exe`.

## 2. Keep Documentation Synced
- Whenever you add a new `frogger.ini` key, CLI flag, hotkey, runtime hook, or architectural invariant, keep `README.md` and active specs updated.
- **Use en-dashes (`–`), never em-dashes (`—`):** Avoid em-dashes in READMEs, specs, plans, and comments/docstrings; use en-dashes (`–`) or standard hyphens instead.

## 3. Elephant-Goldfish Gate (`recomp-egm-review`), QA Bug-Hunter (`recomp-qa-hunter`) & Visual Scout (`recomp-visual-scout`)
- Any new subsystem, menu/state-machine refactor, renderer/shader/interpolation change, input pipeline change, networking protocol, or restored-content integration needs a self-contained spec (`specs/<feature>.md`) that has passed a **Goldfish Spec Review** before implementation, and a **Goldfish Diff Review** after build & automated verification (`recomp-egm-review`).
- A Goldfish review only counts if it ran in **fresh subagents** (`ground_truth`, `engine_safety`, `regression`) that saw only the spec/diff, the cited source files, and read-only inspection of `build/frogger.exe` / `resources/`.
- **Visual Checkpoints (`recomp-visual-scout`):** After building any visual, UI/menu, renderer/shader, animation/60-FPS, or map/restored-content change, invoke the 5th agent **`recomp-visual-scout`** (`python qa/visual_scout.py --mode checkpoint|burst ...`) to capture full-resolution periodic PNG sequences, 2x detail crops, and A/B comparisons under `screenshot/review/` and inspect them via vision – separating real recomp bugs from original 1997 retail behavior. Also available in `--mode live` to capture periodic screenshots during manual playtesting or review manual `Ctrl+F12` captures.
- Before declaring any milestone gate passed, also run the 4th agent **`recomp-qa-hunter`** (`python qa/run_qa.py --mode full`) to execute automated visual, even/odd `MRFrame_index` flicker, gameplay/60-FPS-parity, crash/heap, and audio-sanity sweeps across all 38 retail maps and menus, inspecting the generated PNG contact sheets via vision.
