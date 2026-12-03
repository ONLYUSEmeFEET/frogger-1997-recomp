# Contributing to Frogger (1997) Windows 11 Native Recomp

Thanks for helping improve Frogger (1997) Native Recomp!

## Rules of the Road

1. **No Copyrighted Assets:** Never commit retail or prototype disc images (`.bin`, `.cue`, `.iso`), `.MWD`/`.VAB`/`.STR`/`.MAP` game files, or extracted copyrighted textures/audio. All PRs must remain 100% clean source code, tooling, and documentation.
2. **Preserve Vanilla Retail Defaults:** Keep shipped `frogger.ini` at **Vanilla (`content_mode = 0`)** and preserve authentic 1997 retail gameplay physics, collision hitboxes, and save compatibility.
3. **Verify Before Submitting:**
   - Build cleanly with zero errors: `cmake --build build --target frogger -j 4`
   - Run the automated QA sweep against your own retail PS1 disc: `python qa/run_qa.py --mode quick`
   - For renderer, UI, or gameplay changes, also run `python qa/run_qa.py --mode full` and verify 30 FPS vs 60 FPS parity.
4. **Keep Docs Synced:** Update `README.md` whenever you add or change a `frogger.ini` option, CLI flag, hotkey, or menu feature.

## Pull Request Checklist
- [ ] Builds cleanly with MinGW-w64 (`i686-w64-mingw32`, CMake + Ninja)
- [ ] `python qa/run_qa.py --mode quick` passes with `0` failures
- [ ] No copyrighted assets, save files, logs, or binary toolchains included in the diff
- [ ] `README.md` updated if user-facing behavior changed
