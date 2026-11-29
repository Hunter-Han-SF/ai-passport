param(
    [switch]$BuildOnly,
    [switch]$SmokeTest
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$srcDir = Join-Path $PSScriptRoot "pc_sim"
$buildDir = Join-Path $repoRoot "build\pc_sim"

function Find-ToolDir {
    param([string]$ExeName, [string[]]$CandidateGlobs)
    $cmd = Get-Command $ExeName -ErrorAction SilentlyContinue
    if ($cmd) { return Split-Path $cmd.Source -Parent }
    foreach ($glob in $CandidateGlobs) {
        $match = Get-ChildItem -Path (Join-Path $glob $ExeName) -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($match) { return $match.DirectoryName }
    }
    throw "Required tool not found: $ExeName"
}

$cmakeDir = Find-ToolDir "cmake.exe" @("C:\Espressif\tools\cmake\*\bin")
$ninjaDir = Find-ToolDir "ninja.exe" @("C:\Espressif\tools\ninja\*")
$gccDir = Find-ToolDir "gcc.exe" @(
    (Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages\BrechtSanders.WinLibs*\mingw64\bin"),
    "C:\msys64\mingw64\bin"
)

$env:PATH = "$cmakeDir;$ninjaDir;$gccDir;$env:PATH"

$cmakeExe = Join-Path $cmakeDir "cmake.exe"
$gccExe = (Join-Path $gccDir "gcc.exe") -replace '\\', '/'
$ninjaExe = (Join-Path $ninjaDir "ninja.exe") -replace '\\', '/'

Write-Host "Configuring PC simulator in $buildDir ..."
& $cmakeExe -S $srcDir -B $buildDir -G Ninja `
    "-DCMAKE_BUILD_TYPE=Release" `
    "-DCMAKE_C_COMPILER=$gccExe" `
    "-DCMAKE_MAKE_PROGRAM=$ninjaExe"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building tarantula_sim.exe ..."
& $cmakeExe --build $buildDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exePath = Join-Path $buildDir "tarantula_sim.exe"
if (-not (Test-Path $exePath)) {
    throw "Build completed without producing $exePath"
}

if ($SmokeTest) {
    Write-Host "Running smoke test ..."
    $proc = Start-Process -FilePath $exePath -ArgumentList "--smoke-test" -Wait -PassThru
    if ($proc.ExitCode -ne 0) {
        throw "Smoke test exited with code $($proc.ExitCode)"
    }
    Write-Host "PC Simulator smoke test: PASS"
    exit 0
}

if (-not $BuildOnly) {
    Write-Host "Launching $exePath ..."
    Start-Process -FilePath $exePath
}
