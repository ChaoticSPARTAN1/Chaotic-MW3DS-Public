# Ground contacts between monitor probes and genuine-fall controls; no game data.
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
    $unit = Join-Path $buildPath 'player-airtime-unit'
    New-Item -ItemType Directory -Path $unit -Force | Out-Null
    $entry = Join-Path $unit 'game-entry.o'
    $fixture = Join-Path $unit 'fixture.o'
    $exe = Join-Path $unit 'test.exe'
    python -m ziglang c++ -c tools/test/native/main_native.cpp @flags -Dmain=mw3ds_game_main -o $entry
    if ($LASTEXITCODE -ne 0) { throw 'Native entry compilation failed.' }
    python -m ziglang c++ -c tools/test/test_player_airtime.cpp @flags -o $fixture
    if ($LASTEXITCODE -ne 0) { throw 'Fixture compilation failed.' }
    $objects = @(Get-ChildItem -LiteralPath (Join-Path $buildPath 'obj') -Filter '*.o' |
        Where-Object Name -ne 'main_native.o' | ForEach-Object FullName)
    python -m ziglang c++ @objects $entry $fixture -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'Fixture link failed.' }
    $env:NATIVE_SD = Join-Path $unit 'sd'
    & $exe
    if ($LASTEXITCODE -ne 0) { throw 'Player airtime checks failed.' }
    $warnings = @(Get-Content -LiteralPath (Join-Path $env:NATIVE_SD '3ds/mw3ds/log.txt') | Select-String 'monitor:')
    if ($warnings.Count -ne 2 -or $warnings[0].Line -notmatch 'the player is falling' -or
        $warnings[1].Line -notmatch 'under every floor') { throw 'Expected both genuine-fall controls and no intermittent-air warning.' }
    'PASS: genuine continuous fall and missing-floor warnings preserved'
} finally {
    Pop-Location
    [Environment]::SetEnvironmentVariable('MW3DS_NATIVE_BUILD', $previousBuild)
    [Environment]::SetEnvironmentVariable('NATIVE_SD', $previousSd)
}
