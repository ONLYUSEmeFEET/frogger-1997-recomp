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

# Note: Do NOT bundle frogger.ini inside the release zip!
# Per RecompLauncher best practices, shipping a config file overwrites player
# settings on every update. FroggerConfig_Load() automatically generates a
# clean factory-default frogger.ini on first launch when absent, and
# recomplauncher.json config[0].new seeds first-run defaults for launcher users.

Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zipPath -CompressionLevel Optimal
Write-Host "Created clean release package: $zipPath"
Get-Item $zipPath | Select-Object Name, @{Name="MB";Expression={[math]::Round($_.Length/1MB,2)}}
