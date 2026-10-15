# Actual player/collision code on a synthetic ramp; no private game assets.
param([string]$Build = 'build/player-ramps-unit')
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$buildPath = if ([IO.Path]::IsPathRooted($Build)) { $Build } else { Join-Path $root $Build }
Push-Location $root
try {
    New-Item -ItemType Directory -Path $buildPath -Force | Out-Null
    $exe = Join-Path $buildPath 'test.exe'
    python -m ziglang c++ -O2 -std=c++17 -w -ffp-contract=off -I tools/test/physim/stub -I include `
        tools/test/test_player_ramps.cpp source/player.cpp source/collision.cpp -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'Player ramp fixture build failed.' }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw 'Player ramp fixture failed.' }
} finally { Pop-Location }
