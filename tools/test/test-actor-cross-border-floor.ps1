# Cross-border actors wait for missing support; real falls still apply; no game data.
param([string]$Build = 'build/native')
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$buildPath = if ([IO.Path]::IsPathRooted($Build)) { $Build } else { Join-Path $root $Build }
$previousBuild = $env:MW3DS_NATIVE_BUILD
$previousSd = $env:NATIVE_SD
Push-Location $root
try {
    $env:MW3DS_NATIVE_BUILD = $buildPath
    python tools/test/native/build.py
    if ($LASTEXITCODE -ne 0) { throw 'Native build failed.' }
    $flags = @((Get-Content -LiteralPath (Join-Path $buildPath 'compile-config.json') -Raw | ConvertFrom-Json).flags)
    $unit = Join-Path $buildPath 'actor-cross-border-floor-unit'
    New-Item -ItemType Directory -Path $unit -Force | Out-Null
    $entry = Join-Path $unit 'game-entry.o'
    $fixture = Join-Path $unit 'fixture.o'
    $exe = Join-Path $unit 'test.exe'
    python -m ziglang c++ -c tools/test/native/main_native.cpp @flags -Dmain=mw3ds_game_main -o $entry
    if ($LASTEXITCODE -ne 0) { throw 'Native entry compilation failed.' }
    python -m ziglang c++ -c tools/test/test_actor_cross_border_floor.cpp @flags -o $fixture
    if ($LASTEXITCODE -ne 0) { throw 'Fixture compilation failed.' }
    $objects = @(Get-ChildItem -LiteralPath (Join-Path $buildPath 'obj') -Filter '*.o' |
        Where-Object Name -ne 'main_native.o' | ForEach-Object FullName)
    python -m ziglang c++ @objects $entry $fixture -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'Fixture link failed.' }
    $env:NATIVE_SD = Join-Path $unit 'sd'
    & $exe
    if ($LASTEXITCODE -ne 0) { throw 'Actor cross-border floor checks failed.' }
} finally {
    Pop-Location
    [Environment]::SetEnvironmentVariable('MW3DS_NATIVE_BUILD', $previousBuild)
    [Environment]::SetEnvironmentVariable('NATIVE_SD', $previousSd)
}

