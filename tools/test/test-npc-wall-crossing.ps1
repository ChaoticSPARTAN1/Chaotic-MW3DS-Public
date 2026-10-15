param([Parameter(Mandatory=$true)][string]$Data,[string]$Build='build/native')
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$previousSd=$env:NATIVE_SD
$previousData=$env:MW3DS_DATA
$previousBuild=$env:MW3DS_NATIVE_BUILD
Push-Location $root
try {
    $buildPath=[IO.Path]::GetFullPath($Build)
    $env:MW3DS_NATIVE_BUILD=$buildPath
    python tools/test/native/build.py
    if($LASTEXITCODE -ne 0){throw 'Native build failed'}
    $flags=@((Get-Content -LiteralPath (Join-Path $buildPath 'compile-config.json') -Raw | ConvertFrom-Json).flags)
    $unit=Join-Path $buildPath 'npc-wall-crossing-unit'
    New-Item -ItemType Directory -Path $unit -Force | Out-Null
    $entry=Join-Path $unit 'game-entry.o'
    $fixture=Join-Path $unit 'fixture.o'
    $exe=Join-Path $unit 'test.exe'
    python -m ziglang c++ -c tools/test/native/main_native.cpp @flags -Dmain=mw3ds_game_main -o $entry
    if($LASTEXITCODE -ne 0){throw 'Native entry compilation failed'}
    python -m ziglang c++ -c tools/test/test_npc_wall_crossing.cpp @flags -o $fixture
    if($LASTEXITCODE -ne 0){throw 'Fixture compilation failed'}
    $objects=@(Get-ChildItem -LiteralPath (Join-Path $buildPath 'obj') -Filter '*.o' | Where-Object Name -ne 'main_native.o' | ForEach-Object FullName)
    python -m ziglang c++ @objects $entry $fixture -o $exe
    if($LASTEXITCODE -ne 0){throw 'Fixture link failed'}
    $env:NATIVE_SD=Join-Path $unit 'sd'
    $env:MW3DS_DATA=[IO.Path]::GetFullPath($Data)
    & $exe
    if($LASTEXITCODE -ne 0){throw 'NPC wall-crossing check failed'}
} finally {
    Pop-Location
    [Environment]::SetEnvironmentVariable('NATIVE_SD',$previousSd)
    [Environment]::SetEnvironmentVariable('MW3DS_DATA',$previousData)
    [Environment]::SetEnvironmentVariable('MW3DS_NATIVE_BUILD',$previousBuild)
}
