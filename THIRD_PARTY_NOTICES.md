# Credits & Third-Party Notices

This project would not exist without the work of the original 1997 developers, the Frogger decompilation and preservation community, and open-source PlayStation 1 / PC library authors.

## Original Game Creators (1997)
- **Millennium Interactive / SCE Cambridge Studio** – Original Frogger (1997) PS1/PC design, engine (`MR` API), art, music, and programming (including Tim Closs, Dean Ashton, Martin Kift, William Bell, Gary Richards, and the full 1997 team).
- **Hasbro Interactive** – Original 1997 publisher.
- **Konami Digital Entertainment** – Original Frogger IP owner.

## Frogger (1997) Decompilation & Preservation Community
- **Kneesnap** – Rebuilding and byte-matching `FROG.C` and leading Frogger (1997) reverse-engineering, documentation, and tooling (Highway Frogs / FrogLord).
- **Sonic Dreamcaster** – Extensive help with decompilation setup and function matching.
- **Ethan & decomp.me contributors** – Collaborative matching infrastructure that made byte-accurate function reconstruction possible.
- **mono21400 / Mc-muffin**, **pixel-stuck**, **petrie911**, and everyone in the **Highway Frogs** preservation community who contributed to matching and documenting Frogger (1997).

## Open-Source Libraries & Components

### PsyCross (`third_party/psycross/`)
- **Copyright (c) 2020 REDRIVER2 Project** (OpenDriver2 / PsyCross contributors)
- **License:** MIT License (see `third_party/psycross/LICENSE`)
- Provides the PlayStation 1 PSY-Q / GTE / GPU / CDFS / SPU compatibility layer running on modern OpenGL 3.3, SDL2, and OpenAL, extended here with widescreen Hor+, PGXP depth/perspective options, MSAA, and Win32 windowing helpers.

### SDL2 (Simple DirectMedia Layer)
- **Copyright (c) Sam Lantinga and SDL contributors**
- **License:** zlib License (<https://www.libsdl.org/license.php>)
- Used for native Windows window management, OpenGL context creation, keyboard/mouse input, and 4-player gamepad support.

### OpenAL Soft
- **Copyright (c) Chris Robinson and OpenAL Soft contributors**
- **License:** GNU Lesser General Public License v2.0+ (LGPL-2.0-or-later)
- Dynamically linked (`OpenAL32.dll` / `soft_oal.dll`) for 3D SPU/VAB sound effects and XA/CDDA audio playback.

### GLAD (OpenGL Loader-Generator)
- **Copyright (c) David Herberth**
- **License:** MIT License
- Used to load OpenGL 3.3 Core functions on Windows.

### stb_image / Public-Domain PNG Loading
- **stb_image** by Sean Barrett (Public Domain / MIT) – Used for loading user custom skin PNGs and gallery images.

### MinGW-w64 / GCC / CMake / Ninja
- Used to build the 32-bit native Windows executable (`i686-w64-mingw32`) with ABI-faithful 32-bit pointer layout matching the original PS1 engine.
