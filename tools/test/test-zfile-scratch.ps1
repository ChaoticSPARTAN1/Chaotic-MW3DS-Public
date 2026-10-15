# Compressed reader allocation-failure checks; no game data required.
param([string]$Build = 'build/native')
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$buildPath = if ([IO.Path]::IsPathRooted($Build)) { $Build } else { Join-Path $root $Build }
$previousBuild = $env:MW3DS_NATIVE_BUILD
Push-Location $root
try {
    $env:MW3DS_NATIVE_BUILD = $buildPath
    python tools/test/native/build.py
    if ($LASTEXITCODE -ne 0) { throw 'Native build failed.' }
    $flags = @((Get-Content -LiteralPath (Join-Path $buildPath 'compile-config.json') -Raw | ConvertFrom-Json).flags)
    $unit = Join-Path $buildPath 'zfile-scratch-unit'
    New-Item -ItemType Directory -Path $unit -Force | Out-Null
    $entry = Join-Path $unit 'game-entry.o'
    $fixture = Join-Path $unit 'fixture.o'
    $exe = Join-Path $unit 'test.exe'
    python -m ziglang c++ -c tools/test/native/main_native.cpp @flags -Dmain=mw3ds_game_main -o $entry
    if ($LASTEXITCODE -ne 0) { throw 'Native entry compilation failed.' }
    # The fixture compiles the actual reader with allocation failure injection.
    python -m ziglang c++ -c tools/test/test_zfile_scratch.cpp @flags -o $fixture
    if ($LASTEXITCODE -ne 0) { throw 'Fixture compilation failed.' }
    $zlib = Join-Path $buildPath 'zlib'
    $zutil = Join-Path $unit 'zutil-failure.o'
    # Fail zlib's default allocator as well, so the old uncompress path cannot
    # silently allocate ordinary scratch memory outside the fixture's controls.
    python -m ziglang cc -c (Join-Path $zlib 'zutil.c') -O2 -I $zlib -Dmalloc=test_zlib_malloc -Dfree=test_zlib_free -o $zutil
    if ($LASTEXITCODE -ne 0) { throw 'zlib failure injection compilation failed.' }
    $objects = @(Get-ChildItem -LiteralPath (Join-Path $buildPath 'obj') -Filter '*.o' |
        Where-Object Name -notin @('main_native.o', 'zfile.o', 'z_zutil.o') | ForEach-Object FullName)
    python -m ziglang c++ @objects $entry $fixture $zutil -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'Fixture link failed.' }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw 'Compressed reader allocation checks failed.' }
} finally {
    Pop-Location
    [Environment]::SetEnvironmentVariable('MW3DS_NATIVE_BUILD', $previousBuild)
}
