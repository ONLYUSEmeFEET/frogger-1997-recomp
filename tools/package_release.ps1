# Packages a clean, legally compliant Windows release zip for GitHub Releases & RecompLauncher.
# Contains ZERO copyrighted game/prototype assets.
param(
    [string]$Version = "v1.0.0"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$stage = Join-Path $root "build\release_stage"
$zipName = "frogger-1997-recomp-$Version-windows-x86.zip"
$zipPath = Join-Path $root "build\$zipName"

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $stage "mods") | Out-Null

$required = @(
    @{ Src = "build\frogger.exe";          Dst = "frogger.exe" },
    @{ Src = "build\SDL2.dll";             Dst = "SDL2.dll" },
    @{ Src = "build\OpenAL32.dll";         Dst = "OpenAL32.dll" },
    @{ Src = "recomplauncher.json";        Dst = "recomplauncher.json" },
    @{ Src = "LICENSE";                    Dst = "LICENSE" },
    @{ Src = "THIRD_PARTY_NOTICES.md";     Dst = "THIRD_PARTY_NOTICES.md" },
    @{ Src = "README.md";                  Dst = "README.md" },
    @{ Src = "mods\README.md";             Dst = "mods\README.md" }
)

foreach ($item in $required) {
    $srcPath = Join-Path $root $item.Src
    if (-not (Test-Path $srcPath)) {
        throw "Missing required release file: $srcPath"
    }
    Copy-Item -Force $srcPath (Join-Path $stage $item.Dst)
}

# Strip debug symbols from the staged release executable for a cleaner, smaller PE binary
$stripExe = Join-Path $root "third_party\mingw32\bin\strip.exe"
if (-not (Test-Path $stripExe)) {
    $stripCmd = Get-Command strip.exe -ErrorAction SilentlyContinue
    if ($stripCmd) { $stripExe = $stripCmd.Source } else { $stripExe = $null }
}
if ($stripExe) {
    & $stripExe --strip-all (Join-Path $stage "frogger.exe")
}

# Write clean factory-default frogger.ini (Vanilla content_mode = 0, PGXP = 0, Retro Center Camera = 0)
$cleanIni = @"
# Frogger (1997) Windows 11 Native Recomp Configuration

[Display]
window_width = 1280
window_height = 720
display_monitor = 0
# fullscreen: 0 = Windowed, 1 = Borderless Fullscreen, 2 = Exclusive Fullscreen
fullscreen = 0
vsync = 1
widescreen = 1
pgxp_zbuffer = 0
pgxp_texcorr = 0
bilinear_filter = 1
camera_distance_scale = 1.40
retro_center_camera = 0

[Graphics]
# Opt-in OpenGL 3.3 visual enhancements (all 0 / OFF by default for authentic 1997 PS1 visuals)
msaa_samples = 0
water_reflections = 0
dynamic_lights = 0
bloom = 0
soft_shadows = 0
hd_textures = 0

[Audio]
music_volume = 3
sfx_volume = 5

[Gameplay]
logic_hz = 30
interpolate_frames = 1
target_render_fps = 60
starting_lives = 3
difficulty = 1
content_mode = 0
skip_fmv = 1

[Paths]
disc_image = resources/discs/Frogger (USA)/Frogger (USA).bin
pc_disc_image =
ost_dir =
mods_dir = mods
save_file = saves/frogger.sav

[Network]
net_player_name = PLAYER
net_last_ip = 127.0.0.1
net_port = 2302

[FrogCustomizer]
# Active player appearance always resets to Classic Green Frogger on startup.
# Reusable saved custom RGB color slots (format: used,r,g,b)
saved_color_1 = 0,64,200,48
saved_color_2 = 0,64,200,48
saved_color_3 = 0,64,200,48
saved_color_4 = 0,64,200,48
saved_color_5 = 0,64,200,48
saved_color_6 = 0,64,200,48
saved_color_7 = 0,64,200,48
saved_color_8 = 0,64,200,48
"@
[System.IO.File]::WriteAllText((Join-Path $stage "frogger.ini"), $cleanIni, (New-Object System.Text.UTF8Encoding($false)))

Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zipPath -CompressionLevel Optimal
Write-Host "Created clean release package: $zipPath"
Get-Item $zipPath | Select-Object Name, @{Name="MB";Expression={[math]::Round($_.Length/1MB,2)}}
