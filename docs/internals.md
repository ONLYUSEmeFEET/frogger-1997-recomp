# Frogger (1997) Native Recomp: Technical Internals

This document covers the architecture, rendering pipeline, disc streaming formats, modding layout, and automated QA suite for `frogger-1997-recomp`.

## Architecture & Toolchain

- **32-Bit ABI Parity:** Built with 32-bit MinGW-w64 (`i686-w64-mingw32`) so pointer widths and struct layouts match the original 1997 PlayStation 1 and Win95 C codebase.
- **Compatibility Layer:** Uses a modified MIT-licensed **PsyCross** (`third_party/psycross/`) for PSY-Q, GTE, GPU, and SPU emulation over OpenGL 3.3, SDL2, and OpenAL Soft.
- **Decoupled Simulation & Interpolation:** Original gameplay simulation runs at deterministic `30 Hz` (NTSC) or `25 Hz` (PAL/PC). The renderer interpolates cameras, moving platforms, 16-part skeletal frog transforms, shadows, and tongues to `60`, `120`, `144`, or native refresh rates.
- **PGXP & Graphics FX Defaults:** `pgxp_texcorr = 0` and `pgxp_zbuffer = 0` by default to prevent ground clipping, toggleable in Video Options. Optional OpenGL 3.3 passes include MSAA (`2x`/`4x`/`8x`), Water Shimmer, Dynamic Lights, Bloom, and Soft Shadows. `retro_center_camera = 0` by default.

## Supported Retail Disc Verification

On startup, `frogger.exe` validates ISO9660 retail structures before booting:
- **PlayStation 1 Mode2/2352 (`.bin`/`.cue`):** USA `SLUS_005.06`, PAL EUR `SLES_007.04`, JPN `SLPS_013.99` (verified via `PLAYSTATION` + `FROGPSX.MWD`).
- **Windows 95 PC Retail (`.bin`/`.cue`/`.iso`, including v3.0e):** Verified via `FROGGER/FROGPSX.MWD` + `FROGGER/FROGGER.EXE`.
- **Control Menu Icons:** Uses authentic 1997 PC `OPT_VRAM.VLO` 3D Keyboard, Gamepad, None (`X`), and `1UP`-`4UP` icons across both PS1 and PC setups.

## Disc Audio & FMV Streaming

- **PS1 Discs:** Streams XA-ADPCM music tracks (`L_TUNES1..5.STR`) and MDEC v2 `.STR` FMVs directly from `.bin` sectors.
- **PC Discs:** Streams Red Book CD-DA audio tracks via companion `.cue` and decodes Escape 130 `.RPL` FMVs (`VIDEO/HASLOGO.RPL`, `INTRO.RPL`, `OUTRO.RPL`, `CREDITS.RPL`) natively without external WAV or video files.

## Networking & Multi-Instance Architecture

- **TCP/IP Lockstep:** TCP port `2302` for deterministic lockstep input exchange with causal state-hash desync verification; UDP port `2303` for LAN session broadcast discovery.
- **Multi-Monitor Spawn:** Uses `--multi-instance`, `--pad <0..3>`, and `--mute-bgm` for synchronized secondary windows on the same host.

## 3D Frog Customizer & Mod Packs

- **Built-In Models & RGB Targets:** Supports 30 built-in playable models (`--frog-model`) with bit-identical retail collision hitboxes. Frogs use selective skin-only recoloring plus independent `PRIMARY SKIN`, `BACK STRIPE` (`--frog-stripe R,G,B`), and `FEET SOLES` (`--frog-feet R,G,B`) targets. Vehicles and props use multiplicative RGB tinting.
- **Saved Colors & Config:** `saved_color_1..8` in `frogger.ini`. Language codes: `0` English, `1` Italian, `2` German, `3` French, `4` Spanish. Content mode: `content_mode = 0` (Vanilla) or `1` (Restored). Visual style: `visual_style = 0|1`, `pc_true_color = 1|0`.
- **Export & Custom Packs:** `--export-models` writes Wavefront `.obj`, `.mtl`, and `skin.png` into `exports/`. Custom PNG skins, `.obj` meshes, and native `.mof`/`.xmr` packs load from `mods/frogs/<pack>/`.
- **1981 Arcade Mode:** Native C 1:1 arcade ruleset rendered on `ORG1` using PS1 `THEME_ORG` 3D models. Persistent Top-10 high scores are stored in `arcade_highscores.dat` alongside atomic crash-safe `saves/frogger.sav`.

## Automated QA Suite

```powershell
python qa/run_qa.py --mode quick   # ~30s: 16 maps + 9 menus/configs + 30/60 FPS parity + gameplay checks
python qa/run_qa.py --mode full    # ~2-3 min: full retail map sweep + visual contact sheets
```

## Debug Hotkeys

- `F1`: Debug HUD Overlay (or Net Telemetry during Network Race).
- `F2`: Wireframe Mode.
- `F3`: Debug Cheats (Timer Freeze + No-Collision; disabled in Network and Arcade modes).

## Decompilation & Preservation Credits

- **Kneesnap:** Byte-matching decompilation of `FROG.C` and Highway Frogs / FrogLord tooling.
- **quarrel07 (`frogger-pc-decomp`):** Byte-matching decompilation of 1997 Windows PC `FROGGER.EXE` v3.0e used to verify PC VLO cropping/alpha, CD-DA track mapping, looping PCM SFX, `.RPL` FMVs, and PC cheat phrases.
- **Community Contributors:** Sonic Dreamcaster, Ethan & decomp.me contributors, mono21400 / Mc-muffin, pixel-stuck, and petrie911.
