# Optional User Mods (`mods/`)

No copyrighted game assets are distributed in this repository. You can optionally place your own loose mod files here to override assets or add custom playable characters without repacking your PS1 disc image.

## Custom Playable Frog Packs (`mods/frogs/<pack_name>/`)

Create a folder with an alphanumeric name (`A-Z`, `a-z`, `0-9`, `_`, `-`) under `mods/frogs/` containing any of:

- **`skin.png`** (or any `*.png` alone) – Planar PNG skin texture projected onto Classic Frogger's 16-part animated rig while keeping eyes and tongue intact.
- **`model.obj`** (with optional `skin.png`) – Wavefront `.obj` mesh (up to 512 KB, 2048 vertices, 1024 polygons), auto-centered and scaled to Frogger's retail collision hitbox.
- **`model.mof` / `model.xmr`** – Pre-validated native PS1 static `MR_MOF` mesh.

Custom packs appear automatically in **Options -> Gameplay Options -> Frog Customizer** (and in the Network Race lobby).

## Exporting Built-In Models (`exports/`)

You can export built-in models to Wavefront `.obj` (+ `.mtl` material colors and `skin.png` where applicable) either from **Frog Customizer -> Export Model (.obj)** or via CLI:

```
frogger.exe --export-models
```

Exported files are written to `exports/<model_name>/` along with a `HOW_TO_EDIT.txt` guide. To edit them within the PS1 model spec (under 2,048 vertices, 1,024 polygons, and 512 KB), we recommend:
- **Blender** (`https://www.blender.org`) – Free, open-source 3D editor with full `.obj`/`.mtl` and UV support.
- **Blockbench** (`https://www.blockbench.net`) – Free, lightweight editor ideal for low-poly PS1-style modeling and pixel-art UV texturing, with built-in `.obj` export.

Once edited, copy your folder into `mods/frogs/<your_pack_name>/` to play with it in-game.
