# Frogger (1997) Native Recomp

A native Windows 10 and 11 PC port of Millennium Interactive's 1997 *Frogger*. It adds true 16:9 widescreen, high-FPS interpolation, online multiplayer, a 3D Frog Customizer, and a 3D remake of the 1981 arcade game.

*AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.*

<p align="center">
  <a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
</p>

<p align="center">
  <img src="docs/screenshots/retro_stage1_hd.png" alt="Frogger (1997) Native Recomp Retro Stage 1 HD">
</p>

## Screenshots

| 4-Player Local Splitscreen Multiplayer | Suburbia Lily Islands (16:9 HD) |
| :---: | :---: |
| ![4-Player Multiplayer](docs/screenshots/4p_multiplayer.png) | ![Suburbia HD](docs/screenshots/suburbia_hd.png) |

| 3D Frog Customizer | Host Network and Multi-Monitor Lobby |
| :---: | :---: |
| ![3D Frog Customizer](docs/screenshots/frog_customizer.png) | ![Network Lobby](docs/screenshots/network_lobby.png) |

| Main Menu (3D Pond with Mouse Support) | 1981 Arcade Mode (3D Remake) |
| :---: | :---: |
| ![Main Menu](docs/screenshots/main_menu.png) | ![1981 Arcade Mode](docs/screenshots/arcade_mode.png) |

## What's New Over the Original Game

- **Widescreen and High-FPS Smoothness:** Play in true 16:9 widescreen or classic 4:3 at 1080p, 1440p, or 4K. Motion interpolates smoothly up to 60, 120, or 144 FPS while keeping the original 1997 gameplay speed identical.
- **Optional Visual Upgrades:** Stick to crisp 1997 textures or turn on bilinear filtering, anti-aliasing, water shimmer, dynamic lights, bloom, and soft shadows in Video Options. You can also zoom the camera out and toggle a fixed Retro Center Camera for classic stages.
- **Modern Menus and Full Mouse Support:** Hover, click, drag sliders, and spin 3D models with your mouse across every menu. Press `Esc` or `Enter` mid-level for instant pause, restart, and live options. One-click presets let you jump between Authentic 1997 PS1, Modern HD, and Restored Definitive settings.
- **4-Player Splitscreen and Network Race:** Play 2-4 player splitscreen with keyboard and up to 4 gamepads. Host or join TCP/IP races over LAN or the Internet, or click **Launch 2nd Screen** to run a second full-screen window on another monitor.
- **3D Frog Customizer:** Choose from 30 built-in playable models, including Classic Frogger, baby frogs, animals, and all 7 Stage 1 Retro vehicles. Recolor skin, back stripes, and feet soles separately with 8 saved color slots. Export models to `.obj` or load custom packs from `mods/frogs/`.
- **1981 Arcade Mode in 3D:** Launch **ARCADE** from the Main Menu for a 1:1 remake of the 1981 *Frogger* arcade ruleset using the PS1 3D models and Retro soundtrack. Supports 1-player and 2-player alternating play with a persistent Top-10 high score table.
- **PS1 and PC Disc Support:** Streams original music and cutscenes directly from your PlayStation 1 or 1997 Windows PC retail disc image. Pair both discs to switch between PS1 and PC visual styles in-game.
- **Saves, Languages, and Restored Content:** Progress auto-saves safely after every level and unlock. Gameplay Options lets you pick starting lives (3, 5, or 7), difficulty, and 5 languages. Press `F9` to toggle **Restored Mode**, which unlocks single-player conversions of multiplayer arenas, a Caves lighting fix, and unused completion music.

## How to Play

*Note: No copyrighted game files are included in this repository. You must supply your own legally owned PlayStation 1 (`.bin`) or 1997 Windows PC (`.bin` or `.iso`) copy of Frogger (1997).*

1. Download the latest Windows release archive or install it through **RecompLauncher**.
2. Place your disc image anywhere on your PC (or at `resources/discs/Frogger (USA)/Frogger (USA).bin`).
3. Launch `frogger.exe`. If no disc is at the default path, a file picker asks you to select your `.bin` or `.iso` image.
4. The port verifies your retail disc, saves its path to `frogger.ini`, and boots straight into the game.

## Controls & Hotkeys

All bindings for Players 1-4 can be remapped inside **Options -> Controls**.

| Action | Player 1 (Keyboard) | Player 2 (Keyboard) | Gamepad |
| :--- | :--- | :--- | :--- |
| Hop | `Arrow Keys` or `W/A/S/D` | `I/J/K/L` | `D-Pad` or `Left Stick` |
| Super Hop | `Space`, `Z`, or `Numpad 2` | `Right Shift` | `A` (Cross) |
| Tongue | `X` or `Numpad 1` | `Right Ctrl` | `X` (Square) |
| Croak | `C` or `Numpad 3` | `M` | `B` (Circle) |
| Rotate Camera | `Q` / `E` | `U` / `O` | `LB` / `RB` |
| Pause / Confirm | `Enter` or `Esc` | `P` | `Start` |

| Hotkey | Function |
| :--- | :--- |
| `Alt + Enter` | Toggle Borderless Fullscreen |
| `F4` | Switch 30 Hz (NTSC) and 25 Hz (PAL/PC) logic |
| `F5` | Toggle Bilinear and Sharp PS1 texture filtering |
| `F6` / `F7` | Zoom camera in and out (`0.80x` to `3.50x`) |
| `F8` | Switch 16:9 Widescreen and 4:3 Classic |
| `F9` | Toggle Vanilla and Restored content mode |
| `F10` / `F11` | Cycle Starting Lives (`3/5/7`) / Difficulty |
| `F12` | Quick-save progress and `frogger.ini` |
| `PrintScreen` or `Ctrl + F12` | Save lossless PNG screenshot to `screenshot/` |
| `Shift + F1..F6` | Built-in cheats (Infinite Lives, Unlock Zones/Levels, Freeze Timer, Invincibility, Tile Overlay; disabled in Network and Arcade modes) |

## Command-Line Options

| Flag | Description |
| :--- | :--- |
| `--disc <path>` | Override the PS1 or PC disc image path without editing `frogger.ini` |
| `--pc-disc <path>` | Pair a 1997 PC disc alongside a PS1 disc to enable live PS1/PC style switching |
| `--visual-style <ps1\|pc>` | Choose PS1 or PC visual style when both discs are configured |
| `--pc-color <32\|16>` | Choose 32-bit True Color or 16-bit retro color quantization for PC textures |
| `--vanilla` / `--restored` | Start in strict Vanilla or Restored content mode |
| `--widescreen` / `--classic-43` | Force 16:9 widescreen or 4:3 aspect ratio |
| `--render-fps <0\|30\|60\|120\|144>` | Override render framerate (`0` matches monitor refresh rate) |
| `--logic-hz <25\|30>` | Override simulation tick rate |
| `--enhanced` | Temporarily enable all OpenGL 3.3 visual enhancements |
| `--boot-arcade` | Boot directly into 1981 Arcade Mode |
| `--host [port]` / `--join <ip[:port]>` | Launch directly into Network Race Host or Join lobby |
| `--pad <0..3>` / `--mute-bgm` / `--multi-instance` | Isolate controller and audio for multi-monitor sessions |
| `--frog-slot <0..3>` / `--frog-model <id>` / `--frog-rgb <R,G,B>` / `--frog-mod <pack>` | Override a player's custom frog model, tint, or mod pack |
| `--map <id>` / `--players <1..4>` | Boot directly into a specific stage |
| `--museum [0..2]` | Open the Bonus & Archive Museum (`0` Gallery, `1` Models, `2` Timeline) |

## Building from Source

Requires 32-bit MinGW-w64 (`i686-w64-mingw32`), CMake, Ninja, 32-bit SDL2 in `third_party/SDL2/`, and 32-bit OpenAL Soft in `third_party/openal-soft/`.

```powershell
cmake -S . -B build -G Ninja `
  -DCMAKE_C_COMPILER=i686-w64-mingw32-gcc `
  -DCMAKE_CXX_COMPILER=i686-w64-mingw32-g++ `
  -DCMAKE_BUILD_TYPE=Release

cmake --build build --target frogger -j 4
```

## Good to Know

- Supports PlayStation 1 USA, PAL Europe, and Japan retail `.bin`/`.cue` images, plus 1997 Windows 95 PC retail `.bin`/`.cue`/`.iso` images.
- Active frog customizer colors reset to Classic Green Frogger on startup, while your 8 saved color slots persist in `frogger.ini`.
- Hosting an Internet race requires forwarding TCP port `2302` on your router (LAN discovery uses UDP port `2303`).
- The Bonus & Archive Museum unlocks when you supply optional archive files in `mods/museum/`.

## Technical Details

For PsyCross rendering internals, disc streaming formats, mod export pipelines, and automated QA suites, read [`docs/internals.md`](docs/internals.md).

---

Created by [ONLYUSEmeFEET](https://github.com/ONLYUSEmeFEET) with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity, with gratitude to Millennium Interactive, Kneesnap, quarrel07, the Frogger decompilation community, and the OpenDriver2/PsyCross authors. Licensed under [LICENSE](LICENSE); see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for third-party notices.
