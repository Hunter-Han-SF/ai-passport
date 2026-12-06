param(
    [switch]$BuildOnly,
    [switch]$SelfTest,
    [string]$DumpDir = ""
)

# PC simulator for the Glock 17 gun simulator (tools/pc_sim). It needs cmake and ninja
# from the ESP-IDF tools and a MinGW-w64 gcc; anything already on PATH wins.
$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$sourceDir = Join-Path $PSScriptRoot "pc_sim"
$buildDir = Join-Path $repoRoot "build\pc_sim_gun"

if (-not (Test-Path (Join-Path $repoRoot "managed_components\lvgl__lvgl\lvgl.h"))) {
    throw "LVGL sources are missing under managed_components/. Build the firmware once first (for example: ./tools/validate.sh --firmware) so the ESP-IDF component manager downloads them."
}

function Find-ToolDir {
    param([string]$ExeName, [string[]]$CandidateGlobs)
    $command = Get-Command $ExeName -ErrorAction SilentlyContinue
    if ($command) { return (Split-Path $command.Source -Parent) }
    foreach ($glob in $CandidateGlobs) {
        $match = Get-ChildItem -Path (Join-Path $glob $ExeName) -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($match) { return $match.DirectoryName }
    }
    throw "Required tool not found: $ExeName. Activate ESP-IDF 5.5.3 (it provides cmake and ninja), install a MinGW-w64 gcc, or put them on PATH."
}

$toolRoots = @()
if ($env:IDF_TOOLS_PATH) { $toolRoots += $env:IDF_TOOLS_PATH }
$toolRoots += (Join-Path $env:USERPROFILE ".espressif\tools"), "C:\Espressif\tools"

$cmakeDir = Find-ToolDir "cmake.exe" @($toolRoots | ForEach-Object { Join-Path $_ "cmake\*\bin" })
$ninjaDir = Find-ToolDir "ninja.exe" @($toolRoots | ForEach-Object { Join-Path $_ "ninja\*" })
$gccDir = Find-ToolDir "gcc.exe" @(
    (Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages\BrechtSanders.WinLibs*\mingw64\bin"),
    "C:\msys64\mingw64\bin"
)

$env:PATH = "$cmakeDir;$ninjaDir;$gccDir;$env:PATH"
$cmake = Join-Path $cmakeDir "cmake.exe"
$gcc = (Join-Path $gccDir "gcc.exe") -replace '\\', '/'
$ninja = (Join-Path $ninjaDir "ninja.exe") -replace '\\', '/'

Write-Host "Configuring the PC simulator in $buildDir ..."
& $cmake -S $sourceDir -B $buildDir -G Ninja `
    "-DCMAKE_BUILD_TYPE=Release" `
    "-DCMAKE_C_COMPILER=$gcc" `
    "-DCMAKE_MAKE_PROGRAM=$ninja"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building gun_sim.exe ..."
& $cmake --build $buildDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exe = Join-Path $buildDir "gun_sim.exe"
if (-not (Test-Path $exe)) {
    throw "Build finished without producing $exe"
}

# The self-test drives the real window procedure and render path without showing a window.
if ($SelfTest) {
    if (-not $DumpDir) { $DumpDir = Join-Path $buildDir "selftest" }
    New-Item -ItemType Directory -Force -Path $DumpDir | Out-Null
    $process = Start-Process -FilePath $exe -ArgumentList "--selftest", "`"$DumpDir`"" -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        throw "PC simulator self-test FAILED (exit $($process.ExitCode)). Frames: $DumpDir"
    }
    Write-Host "PC simulator self-test: PASS (frames in $DumpDir)"
    exit 0
}

if (-not $BuildOnly) {
    Write-Host "Launching $exe ..."
    Start-Process -FilePath $exe
}
