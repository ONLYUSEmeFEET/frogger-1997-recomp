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

## 4. Build, Engine & Release Invariants
- **32-Bit Build Toolchain:** `cmake.exe` and `ninja.exe` live in `third_party/mingw32/bin/`. Always prepend `$PWD\third_party\mingw32\bin` to `$env:PATH` before running `cmake --build build --target frogger -j 4`.
- **60/144 FPS Interpolation Invariant:** Frogger and `MR_OBJ_STATIC` animated entities using `MR_ANIM_ENV_STORE_LW_TRANSFORMS` render from cached `ae_lw_transforms[]` (which `MRAnimEnvUpdateLWTransforms()` skips on repeated cels), and viewports render from `vp_render_matrix` derived from `vp_camera->fr_lw_transform`. Any camera or entity interpolation change must symmetrically refresh `ae_lw_transforms` (`Win32InterpRefreshAnimLWTransforms`) and sync `fr_lw_transform` + `MRUpdateViewportRenderMatrices()`.
- **Shipped Defaults & Customizer Persistence:** Keep shipped defaults at `content_mode = 0` (Vanilla), `pgxp_zbuffer = 0`, `pgxp_texcorr = 0`, and `retro_center_camera = 0`. Active player appearance in Frog Customizer is session-only (always resets to Classic Green Frogger on startup/reload), while `saved_color_1..8` persist in `frogger.ini` and must be preserved by `PR_ROW_RESET_ALL`.
- **Legal & Git Hygiene:** Never commit copyrighted game/prototype assets (`resources/`, `mods/*` other than `mods/README.md`) or prebuilt binary SDKs (`third_party/mingw32/`, `SDL2/`, `openal-soft/`). Preserve runtime PS1 Mode2/2352 disc validation (`ISO9660 PLAYSTATION` + `FROGPSX`) before booting.
- **OpenGL 3.3 State Restoration Around PsyCross:** Any custom OpenGL 3.3 pass (FMV player, overlays, customizer, museum) must save & restore `GL_ARRAY_BUFFER_BINDING`, `GL_ELEMENT_ARRAY_BUFFER_BINDING`, and `GL_DRAW_FRAMEBUFFER_BINDING`/`GL_READ_FRAMEBUFFER_BINDING` (alongside program, VAO, texture, and viewport) and unbind custom GL objects before `glDelete*` – deleting a bound VBO leaves `GL_ARRAY_BUFFER = 0` and crashes `nvoglv32.dll` on the next PsyCross draw.
- **Clean Shutdown & Live-Transition Verification:** `PsyX_Shutdown()` must run `GR_Shutdown()` before `SDL_DestroyWindow(g_window)` (never call `glDelete*` on a destroyed window/context), and Win32 desktop exit paths (Main Menu Quit, FMV window close) must route through `FroggerWin32_RequestCleanExit()` rather than dead PS1 `OPTIONS_PAGE_EXIT` teardown. Before publishing a release, verify live transitions back into PsyCross plus a clean exit (`exit code 0`, no `frogger_crash.log`, `---- LOG CLOSED ----`), not just offline unit or frame dumps.
- **RecompLauncher & CI Packaging:** Never bundle `frogger.ini` inside release zips (RecompLauncher updates would overwrite player settings; rely on `FroggerConfig_Load()` + `recomplauncher.json` `config[0].new`). In 32-bit Windows GitHub Actions CI, fetch official upstream prebuilt SDL2 MinGW and OpenAL Soft Win32 releases rather than removed MSYS2 `mingw-w64-i686-SDL2` / `mingw-w64-i686-openal` packages.
