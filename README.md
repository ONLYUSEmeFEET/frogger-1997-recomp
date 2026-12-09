<div align="center">

# Frogger (1997) – Windows 11 Native Recomp

**A native Windows 10/11 PC port and recompilation of Millennium Interactive's *Frogger* (1997)**  
High-FPS Interpolation • True 16:9 Widescreen • 1981 Arcade Mode • 4-Player Local & TCP/IP Network Race • 3D Frog Customizer

![Platform](https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square)
![Renderer](https://img.shields.io/badge/Renderer-OpenGL%203.3%20%2B%20PsyCross-5586A4?style=flat-square)
![Framerate](https://img.shields.io/badge/Framerate-60%20%2F%20120%20%2F%20144%20FPS-2EA44F?style=flat-square)
![Multiplayer](https://img.shields.io/badge/Multiplayer-4P%20Splitscreen%20%2B%20TCP%2FIP%20LAN-E3B341?style=flat-square)
![License](https://img.shields.io/badge/License-MIT%20(Port%20Code)-blue?style=flat-square)

<br>

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

<br>

![Frogger (1997) Native Recomp – Retro Stage 1 HD](docs/screenshots/retro_stage1_hd.png)

</div>

> **Legal Notice:** This repository contains **zero copyrighted game assets** (no disc images, ROMs, `.MWD`, `.VAB`, `.STR`, `.MAP`, textures, or audio). You **must** supply your own legally owned **Frogger (1997) PlayStation 1 disc image (`.bin`)** to launch the game. On first launch, a Windows file picker will prompt you to select your `.bin` image and validate it before booting.

---

## Screenshots

| 4-Player Local Splitscreen Multiplayer | Suburbia – Lily Islands (16:9 HD) |
| :---: | :---: |
| ![4-Player Multiplayer](docs/screenshots/4p_multiplayer.png) | ![Suburbia HD](docs/screenshots/suburbia_hd.png) |

| 3D Frog Customizer (30 Models + Dual-Tone RGB + OBJ Export) | Host Network / Multi-Monitor Lobby |
| :---: | :---: |
| ![3D Frog Customizer](docs/screenshots/frog_customizer.png) | ![Network Lobby](docs/screenshots/network_lobby.png) |

| Main Menu (3D Pond + Native Mouse Support) | 1981 Arcade Mode (1:1 Remake in 3D) |
| :---: | :---: |
| ![Main Menu](docs/screenshots/main_menu.png) | ![1981 Arcade Mode](docs/screenshots/arcade_mode.png) |

---

## Key Features

### Visuals, Widescreen & High-FPS Smoothness
- **True Hor+ Widescreen & Classic 4:3 (`16:9` / `4:3`)** – Native 1080p/1440p/4K OpenGL 3.3 rendering with live window drag-to-resize, Windowed / Borderless / Exclusive Fullscreen (`Alt+Enter`), multi-monitor targeting, and centered 16:9 HUD.
- **Smooth 60 / 120 / 144 FPS Decoupled Interpolation** – Preserves authentic 1997 PS1 gameplay timing (`30 Hz` NTSC or `25 Hz` PAL/PC logic) while smoothly interpolating cameras, moving platforms, player frogs (including 16-part skeletal transforms so Frogger never jitters on logs, turtles, pelicans, or airplanes), shadows, and tongues.
- **Authentic PS1 Proportions & Optional HD Enhancements** – Crisp sharp PS1 or bilinear texture filtering, optional PGXP perspective/Z-buffer (`pgxp_texcorr = 0` and `pgxp_zbuffer = 0` by default to avoid ground clipping, manually toggleable in Video Options), plus opt-in OpenGL 3.3 **MSAA (`2x`/`4x`/`8x`)**, **Water Shimmer**, **Dynamic Lights**, **Bloom**, and **Soft Shadows**.
- **Adjustable Camera Zoom & Opt-In Retro Center Camera** – Smoothly zoom out (`0.8x` – `3.5x+`) with extended view distance and zoom-proportional bonus bug/particle scaling, plus an opt-in **Retro Center Camera** toggle (`retro_center_camera = 0` by default in Video Options) to lock zoomed-out Retro stages to a full-board arcade view.

### Modern PC Menus, Presets & Full Mouse Support
- **Full Mouse Cursor Support** – Hover, click, drag sliders, drag-orbit 3D models, and right-click Back across every 3D menu (Main Menu, Options Pond lilypads, 3D Level Select) and every HD overlay.
- **Unified Options Hub & Presets/Reset Utility** – Live 3D Options Pond plus HD tabs for **Video & Display**, **Audio** (with live preview), **Controls** (1P–4P keyboard + gamepad remapping & PS1 presets), **Gameplay & Saves**, **Cheats & Debug**, and **Presets & Reset** (one-click **Authentic 1997 PS1**, **Modern HD**, and **Restored Definitive** presets, plus **Reset All Settings to Defaults**).
- **Instant Pause Menu** – Press `Enter` / `Esc` / `Start` mid-level for Resume, Restart Level, live Options, Quit to Level Select, and Quit to Main Menu.

### 4-Player Local Splitscreen & Native TCP/IP Network / Multi-Monitor Race
- **Local 2P–4P Splitscreen** – Classic 4-player race with split-keyboard P2 support and up to 4 SDL2 gamepads.
- **Native TCP/IP Lockstep Networking** – Host or join matches over LAN/Internet (TCP port `2302`, UDP LAN discovery `2303`) with full single-viewport camera & HUD per player (`1UP`–`4UP`), causal state-hash desync verification, and non-freezing local Pause.
- **Single-PC Multi-Monitor Launcher** – Click **Launch 2nd Screen** in the Host Lobby to spawn a synchronized 2nd full-viewport window on another monitor (or side-by-side) with dedicated gamepad isolation (`--pad`) and muted secondary BGM (`--mute-bgm`).

### 3D Frog Customizer – 30 Playable Models, Dual-Tone RGB, Model Export & Saved Colors
- **30 Built-In Playable Models (`--frog-model 0..30`)** – Play as Classic Frogger, MP Frogs 2–4 (Pink / Yellow / Cyan), Golden Frog, all 5 Baby Frogs, Pond Turtle, Lady Frog, 12 bonus animals & props (Squirrel, Swan, Owl, Crocodile, Bat, Rat, Lawn Mower, Oil Drum, Balloon, Jungle Monkey, Bow Wow Dog), and **all 7 Stage 1 Retro vehicles** (Frogger Truck, Green Truck, Retro Lorry, Bulldozer, Blue Car, Purple Car, Orange Car) – all with bit-identical retail collision hitboxes.
- **Primary Skin, Back Stripe & Feet Soles RGB Tinting + 8 Saved Color Slots** – Frogs keep selective skin-only recoloring (preserving white eyes and red tongue) plus independent **Color Targets** (`PRIMARY SKIN`, `BACK STRIPE` via `--frog-stripe R,G,B`, and `FEET SOLES` via `--frog-feet R,G,B`) so you can keep or recolor Frogger's back stripe and feet soles separately. Vehicles, animals, and props get full multiplicative RGB tinting so textures and details stay sharp. Save and reload up to **8 reusable RGB color slots** (`saved_color_1..8` in `frogger.ini`); active appearance always resets to **Classic Green Frogger** upon startup.
- **Custom Mod Packs (`mods/frogs/<pack>/`) & Model Export (`exports/`)** – Export any built-in model to Wavefront `.obj` (+ `.mtl` and `skin.png` where applicable) via **Export Model (.obj)** in the Customizer or `frogger.exe --export-models`, edit it in free PS1-friendly tools like **Blender** or **Blockbench**, and drop your PNG skin, `.obj` mesh, or native `.mof`/`.xmr` into `mods/frogs/` to play locally or over Network Race.

### Quality of Life, Saves & Toggleable Restored Mode
- **Native PS1 & PC Disc Audio & FMV Playback** – Streams all original PlayStation 1 XA-ADPCM music tracks (`L_TUNES1..5.STR`) and MDEC v2 `.STR` FMVs directly from PS1 `.bin` discs, or Red Book CD-DA audio tracks (via companion `.cue`) and native Escape 130 `.RPL` FMVs (`VIDEO/HASLOGO.RPL`, `INTRO.RPL`, `OUTRO.RPL`, `CREDITS.RPL`) directly from 1997 Windows PC retail discs with zero external WAV or video files required. Toggle **Skip FMV** in **Options -> Gameplay & Saves** (or in RecompLauncher) to watch or skip cutscenes.
- **Atomic Crash-Safe Saves (`saves/frogger.sav`)** – Auto-saves atomically on every level completion, zone/level unlock, and high score, plus a best-effort emergency save in the Win32 crash handler (with full RecompLauncher Cloud Saves, 240p ReShade Looks, and Big Picture fullscreen support).
- **Japanese PS1 Options & Multi-Language Support** – Configurable starting lives (`3 / 5 / 7`), difficulty (`Easy` with no timeout deaths / `Normal` / `Hard`), and native PS1 `language` (`0` = English, `1` = Italian, `2` = German, `3` = French, `4` = Spanish in Gameplay Options / `frogger.ini`).
- **Vanilla Default + Toggleable Restored Content** – Ships in **Vanilla (`content_mode = 0`, `language = 0` English)** by default. Toggle **Restored Mode** (`F9` or Gameplay Options) to unlock Single-Player Arcade conversions of multiplayer arenas underneath Jungle, the Caves firefly light fix, and unused completion music.
- **Read-Only Bonus & Archive Museum** – 3-tab archive viewer (**Archive Gallery**, **3D Model Viewer**, **Dev Timeline**) when optional user-supplied archive files are present under `mods/museum/`.

### 1981 Arcade Mode (1:1 Remake in 3D)
- **Classic 1981 Ruleset on PS1 3D Assets** – Launch **ARCADE** directly from the Main Menu (always available in both Vanilla and Restored modes, or via `--boot-arcade`) for a native C 1:1 remake of the 1981 *Frogger* arcade game rendered live on `ORG1` with PS1 `THEME_ORG` 3D models, Retro OST/SFX, native PS1 HUD widgets, and a locked *Centipede*-3D-inspired full-board 3D Stage Camera.
- **Baby Frog Home-Bay Rescues & Strict 1981 Progression** – Pure 4-way hop controls, 3 starting lives, 1-UP at 20,000 points, 30-second frog timer, endless 5-stage difficulty loop (bulldozers, trucks, cars, lorries, logs, diving turtles, river crocodile, home-bay croc head, median & log snakes, otter, bonus fly, and Lady Frog), rescuing all 5 colored PS1 Baby Frogs to clear each stage.
- **1P & 2P Alternating + Persistent Top-10 High Scores** – Supports 1-Player and classic 2-Player Alternating (`1UP`/`2UP`) with a dedicated 3-letter initials Top-10 leaderboard saved to `arcade_highscores.dat` alongside your save file.

---

## Getting Started (Legal Disc Setup)

1. **Obtain your own legally owned copy of *Frogger* (1997)** – supports **PlayStation 1** retail Mode2/2352 `.bin` / `.cue` disc images (**USA `SLUS_005.06`**, **PAL EUR `SLES_007.04`**, and **JPN `SLPS_013.99`**) **OR** **Windows 95 PC** retail `.bin` / `.cue` / `.iso` disc images (`Frogger.bin` / `FROGGER.bin` containing `FROGGER/FROGPSX.MWD` + `FROGGER/FROGGER.EXE`, including PC Retail v3.0e).
2. Place your disc image anywhere on your PC (or at the default path `resources/discs/Frogger (USA)/Frogger (USA).bin`).
3. Launch **`frogger.exe`**:
   - If the disc is not at the default path, a **Windows File Picker** will open automatically so you can select your PS1 `.bin` or PC `.bin`/`.iso` image.
   - The recomp verifies the ISO9660 PS1 (`PLAYSTATION` + `FROGPSX.MWD`) or PC (`FROGGER/FROGPSX.MWD` + `FROGGER/FROGGER.EXE`) retail disc structure, saves the path to `frogger.ini`, and boots straight into the game.
4. The Controls Configuration menu always displays the authentic 1997 PC `OPT_VRAM.VLO` 3D Keyboard, Gamepad, None (`X`), and `1UP`–`4UP` icons on both PS1 and PC disc setups.

---

## Building from Source (Windows)

### Prerequisites
- **32-bit MinGW-w64 GCC (`i686-w64-mingw32`)** + **CMake** + **Ninja** (32-bit ABI matches the original 1997 PS1 pointer layout).
- **SDL2** (`i686-w64-mingw32` development package) placed at `third_party/SDL2/`
- **OpenAL Soft** (`Win32` development package) placed at `third_party/openal-soft/`
- *(Already included in this repo)* Modified **PsyCross** source under `third_party/psycross/`.

### Configure & Build (PowerShell)
```powershell
cmake -S . -B build -G Ninja `
  -DCMAKE_C_COMPILER=i686-w64-mingw32-gcc `
  -DCMAKE_CXX_COMPILER=i686-w64-mingw32-g++ `
  -DCMAKE_BUILD_TYPE=Release

cmake --build build --target frogger -j 4
```
`CMakeLists.txt` automatically copies `SDL2.dll` and `OpenAL32.dll` next to `build/frogger.exe`.

---

## Controls & Hotkeys

### Default In-Game Controls
| Action | Player 1 (Keyboard) | Player 2 (Split-Keyboard) | Gamepad (XInput / SDL2) |
| :--- | :--- | :--- | :--- |
| Hop Up / Down / Left / Right | `Arrow Keys` or `W / S / A / D` | `I / K / J / L` | `D-Pad` / `Left Stick` |
| Super Hop | `Space` / `Z` / `Numpad 2` | `Right Shift` | `A` (Cross) |
| Tongue | `X` / `Numpad 1` | `Right Ctrl` | `X` (Square) |
| Croak (Locate Baby Frogs) | `C` / `Numpad 3` | `M` | `B` (Circle) |
| Rotate Camera Left / Right | `Q` / `E` | `U` / `O` | `LB` / `RB` |
| Pause / Confirm | `Enter` / `Esc` | `P` | `Start` |

*(All bindings for P1–P4 are fully remappable in **Options -> Controls**, including authentic PS1 presets.)*

### Quick Hotkeys
| Key | Function |
| :--- | :--- |
| `Alt + Enter` | Toggle Borderless Fullscreen |
| `F1` / `F2` | Debug HUD Overlay / Wireframe Mode |
| `F4` | Toggle `16:9` Widescreen vs `4:3` Classic |
| `F5` | Cycle Render FPS (`Native` / `60` / `120` / `144`) |
| `F6` / `F7` | Toggle Bilinear Filtering / PGXP Perspective |
| `F8` | Toggle `30 Hz` (NTSC) vs `25 Hz` (PAL/PC) Logic |
| `F9` | Toggle `Vanilla` vs `Restored` Content Mode |
| `F10` / `F11` | Cycle Starting Lives (`3/5/7`) / Difficulty (`Easy/Normal/Hard`) |
| `Ctrl + F12` | Capture Lossless PNG Screenshot (`screenshot/`) |
| `Shift + F1..F6` | Built-in PS1 Cheats (`F1` Infinite Lives, `F2` Unlock Zones, `F3` Unlock Levels, `F4` Freeze Timer, `F5` Invincibility, `F6` Walkable-Tile Overlay) |

---

## Command-Line Reference

| Flag | Description |
| :--- | :--- |
| `--disc <path>` | Override PS1 (`.bin`) or PC (`.bin`/`.iso`) disc image path without modifying `frogger.ini` |
| `--pc-disc <path.bin>` | Optional 1997 PC disc image path (enables in-game PS1 / PC visual style toggle when paired with a PS1 disc) |
| `--visual-style <ps1\|pc>` | Select PS1 or PC (Win95) disc visual style when both `disc_image` and `pc_disc_image` are present (`visual_style = 0\|1` in `frogger.ini`, or toggle in **Options -> Video -> Graphics FX**) |
| `--pc-color <32\|16>` | Select 32-bit True Color (default) or 16-bit Retro PS1-VRAM quantization for PC disc textures (`pc_true_color = 1\|0` in `frogger.ini`, live-toggleable in **Options -> Video -> Graphics FX**) |
| `--vanilla` / `--restored` | Boot in strict Vanilla or Restored content mode |
| `--widescreen` / `--classic-43` | Force `16:9` Hor+ or `4:3` aspect ratio |
| `--render-fps <0\|30\|60\|120\|144>` | Override render framerate (`0` = native monitor refresh) |
| `--logic-hz <25\|30>` | Override simulation logic tick rate |
| `--enhanced` | Transiently enable all OpenGL 3.3 HD enhancements |
| `--host [port]` / `--join <ip[:port]>` | Launch directly into Network Race Host or Join lobby |
| `--pad <0..3>` / `--mute-bgm` / `--multi-instance` | Multi-monitor / multi-instance isolation flags |
| `--frog-slot <0..3>` / `--frog-rgb <R,G,B>` / `--frog-model <0..28>` / `--frog-mod <pack>` | Transiently customize a player's model, RGB tint, or `mods/frogs/` pack |
| `--map <id>` / `--players <1..4>` | Boot directly into a specific stage ID |
| `--museum [0..2]` | Boot directly into the Bonus & Archive Museum (`0` Gallery, `1` 3D Models, `2` Timeline) |

---

## Automated QA Suite

```powershell
python qa/run_qa.py --mode quick   # ~30s: 16 maps + 9 menus/configs + 30/60 FPS parity + gameplay checks
python qa/run_qa.py --mode full    # ~2-3 min: full retail map sweep + visual contact sheets
```

---

## Credits & Acknowledgments

This project stands on the shoulders of the original 1997 developers, the Frogger decompilation community, and open-source PlayStation 1 library authors:

- **Millennium Interactive / SCE Cambridge Studio, Hasbro Interactive, and Konami** – Creators and rights holders of *Frogger* (1997).
- **Kneesnap** – Byte-matching decompilation of `FROG.C` and leadership of the Highway Frogs / FrogLord preservation community.
- **quarrel07 ([frogger-pc-decomp](https://github.com/quarrel07/frogger-pc-decomp))** – Byte-matching decompilation of the 1997 Windows PC release (`FROGGER.EXE` v3.0e + D3D/Glide renderers), used to verify and fix PC VLO cropping/alpha, CD-DA track mapping, looping PCM SFX, `.RPL` FMV playback, and PC pause-screen cheat phrases.
- **Sonic Dreamcaster**, **Ethan & decomp.me contributors**, **mono21400 / Mc-muffin**, **pixel-stuck**, and **petrie911** – Decompilation setup, tooling, and function matching.
- **REDRIVER2 Project (OpenDriver2 / PsyCross)** – MIT-licensed PlayStation 1 PSY-Q / GTE / GPU / SPU compatibility layer (`third_party/psycross/`).
- **SDL2**, **OpenAL Soft**, **GLAD**, **stb_image**, and **MinGW-w64** – Cross-platform windowing, input, 3D audio, OpenGL loading, image decoding, and 32-bit Windows toolchain.

See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for full license texts and legal notices.
