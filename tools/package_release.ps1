# Packages a clean, legally compliant Windows x86 release zip for GitHub Releases & RecompLauncher.
# Contains ZERO copyrighted game/prototype assets and ZERO user frogger.ini configs.
param(
    [string]$Version = "v1.3.4",
    [switch]$ScanVT,
    [switch]$NoStrip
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

# Strip debug symbols from staged MinGW release binaries only (never run GNU strip on MSVC/clang-cl PEs)
if (-not $NoStrip) {
    $stripExe = Join-Path $root "third_party\mingw32\bin\strip.exe"
    if (-not (Test-Path $stripExe)) {
        $stripCmd = Get-Command strip.exe -ErrorAction SilentlyContinue
        if ($stripCmd) { $stripExe = $stripCmd.Source } else { $stripExe = $null }
    }
    if ($stripExe) {
        & $stripExe --strip-all (Join-Path $stage "frogger.exe")
    }
}

# Clean-room & config-safety audit (zero retail assets, zero frogger.ini, zero logs, zero saves)
$forbiddenExt = @(".ini", ".log", ".mwd", ".bin", ".cue", ".iso", ".mdf", ".mds", ".rpl", ".str", ".vlo", ".wad", ".sav")
$stagedFiles = Get-ChildItem -Recurse -File $stage
foreach ($f in $stagedFiles) {
    if ($forbiddenExt -contains $f.Extension.ToLowerInvariant()) {
        throw "CLEAN-ROOM AUDIT FAILED: forbidden file found in release stage: $($f.FullName)"
    }
}

# PE / VirusTotal Heuristic Hygiene Gate on frogger.exe:
#   1. Zero unexpected non-system DLL imports (only SDL2.dll, OpenAL32.dll, Windows system DLLs)
#   2. Zero AV-flagged cross-process injection / process-hollowing APIs
#   3. Embedded VERSIONINFO resource + asInvoker UAC manifest present
$objdump = Join-Path $root "third_party\mingw32\bin\objdump.exe"
if (-not (Test-Path $objdump)) {
    $odCmd = Get-Command objdump.exe -ErrorAction SilentlyContinue
    if ($odCmd) { $objdump = $odCmd.Source } else { $objdump = $null }
}
if ($objdump) {
    $exePath = Join-Path $stage "frogger.exe"
    $peDump = (& $objdump -p $exePath) -join "`n"
    $imports = ($peDump -split "`n" | Select-String "DLL Name:").ForEach({ ($_.Line -replace ".*DLL Name:\s*", "").Trim() })
    Write-Host "frogger.exe static imports:" ($imports -join ", ")
    $allowedDlls = "^(KERNEL32|USER32|GDI32|COMDLG32|SHELL32|ADVAPI32|WINMM|WS2_32|OPENGL32|IMM32|OLE32|OLEAUT32|VERSION|SETUPAPI|msvcrt|SDL2|OpenAL32|api-ms-win-crt-[a-z0-9\-]+)\.dll$"
    foreach ($imp in $imports) {
        if ($imp -notmatch $allowedDlls) {
            throw "DLL HYGIENE FAILED: unexpected static DLL import in frogger.exe: $imp"
        }
    }
    $forbiddenApis = @(
        "WriteProcessMemory", "ReadProcessMemory", "VirtualAllocEx", "VirtualProtectEx",
        "CreateRemoteThread", "NtUnmapViewOfSection", "QueueUserAPC", "SetThreadContext",
        "ResumeThread", "OpenProcess"
    )
    foreach ($api in $forbiddenApis) {
        if ($peDump -match "\b$api\b") {
            throw "VT HYGIENE FAILED: frogger.exe imports AV-flagged cross-process API '$api'!"
        }
    }
    $verInfo = (Get-Item $exePath).VersionInfo
    if (-not $verInfo.FileVersion) {
        throw "VT HYGIENE FAILED: frogger.exe is missing VERSIONINFO metadata!"
    }
    $exeText = [System.IO.File]::ReadAllText($exePath, [System.Text.Encoding]::ASCII)
    if ($exeText -notmatch "asInvoker") {
        throw "VT HYGIENE FAILED: frogger.exe is missing embedded asInvoker UAC manifest!"
    }
    Write-Host "VT Hygiene Gate PASSED: clean DLL imports, 0 cross-process APIs, VERSIONINFO ($($verInfo.FileVersion)), asInvoker manifest verified."
}

# Note: Do NOT bundle frogger.ini inside the release zip!
# Per RecompLauncher best practices, shipping a config file overwrites player
# settings on every update. FroggerConfig_Load() automatically generates a
# clean factory-default frogger.ini on first launch when absent, and
# recomplauncher.json config[0].new seeds first-run defaults for launcher users.

Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zipPath -CompressionLevel Optimal
$hash = (Get-FileHash -Algorithm SHA256 $zipPath).Hash
Write-Host "Created clean release package: $zipPath"
Write-Host "SHA-256: $hash"
Get-Item $zipPath | Select-Object Name, @{Name="MB";Expression={[math]::Round($_.Length/1MB,2)}}

if ($ScanVT) {
    $vtScript = Join-Path $root "tools\vt_scan.py"
    Write-Host "Running live VirusTotal v3 scan on $zipName..."
    & python $vtScript $zipPath
    if ($LASTEXITCODE -ne 0) {
        throw "VIRUSTOTAL GATE FAILED: release zip was flagged (exit=$LASTEXITCODE)."
    }
}
