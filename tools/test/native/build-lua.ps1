# Build a separate Windows interpreter library; the ARM LuaJIT tree is read only.
param([string]$Source = '.tools/luajit-src', [string]$Output = 'build/luajit-native', [string]$Msys2 = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) -Parent
. (Join-Path $root 'tools/build/env.ps1')
function FullPath([string]$path) {
    if ([IO.Path]::IsPathRooted($path)) { return [IO.Path]::GetFullPath($path) }
    return [IO.Path]::GetFullPath((Join-Path $root $path))
}
$sourcePath = FullPath $Source
$outputPath = FullPath $Output
$buildRoot = [IO.Path]::GetFullPath((Join-Path $root 'build')) + [IO.Path]::DirectorySeparatorChar
if (-not $outputPath.StartsWith($buildRoot, [StringComparison]::OrdinalIgnoreCase) -or
    $sourcePath.Equals($outputPath, [StringComparison]::OrdinalIgnoreCase) -or
    $sourcePath.StartsWith($outputPath + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase) -or
    $outputPath.StartsWith($sourcePath + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Lua build output must be under this repository build folder and separate from its source.'
}
$ancestor = $outputPath
while ($ancestor.Length -ge $buildRoot.TrimEnd([IO.Path]::DirectorySeparatorChar).Length) {
    if ((Test-Path -LiteralPath $ancestor) -and
        ((Get-Item -LiteralPath $ancestor -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Lua build output must not pass through a filesystem link.'
    }
    $ancestor = Split-Path $ancestor -Parent
}
if (Test-Path -LiteralPath $outputPath) {
    $links = @(Get-ChildItem -LiteralPath $outputPath -Recurse -Force |
        Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint } | Select-Object -First 1)
    if ($links.Count) { throw 'Existing Lua build output contains a filesystem link.' }
}
foreach ($name in @('src/lua.h', 'src/Makefile', 'dynasm/dynasm.lua', 'Makefile')) {
    if (-not (Test-Path -LiteralPath (Join-Path $sourcePath $name) -PathType Leaf)) { throw "Missing LuaJIT source: $name" }
}
$msysPath = if ($Msys2) { FullPath $Msys2 } else { Get-MwEnv 'MW3DS_MSYS2_DIR' 'the MSYS2 folder' }
$make = Join-Path $msysPath 'usr/bin/make.exe'
$compiler = Join-Path $msysPath 'mingw64/bin/gcc.exe'
if (-not (Test-Path -LiteralPath $make) -or -not (Test-Path -LiteralPath $compiler)) {
    throw 'GNU make and the MinGW64 GCC toolchain are required in the supplied MSYS2 folder.'
}
$previousPath = $env:Path
Push-Location $root
try {
    New-Item -ItemType Directory -Path $outputPath -Force | Out-Null
    # Copy into named subfolders explicitly; Copy-Item of a directory into an
    # existing directory would otherwise create a nested src/src on a rebuild.
    foreach ($name in @('src', 'dynasm')) {
        $destination = Join-Path $outputPath $name
        New-Item -ItemType Directory -Path $destination -Force | Out-Null
        Get-ChildItem -LiteralPath (Join-Path $sourcePath $name) -Force |
            Copy-Item -Destination $destination -Recurse -Force
    }
    Copy-Item -LiteralPath (Join-Path $sourcePath 'Makefile') -Destination (Join-Path $outputPath 'Makefile') -Force
    if (Test-Path -LiteralPath (Join-Path $sourcePath 'COPYRIGHT')) {
        Copy-Item -LiteralPath (Join-Path $sourcePath 'COPYRIGHT') -Destination $outputPath -Force
    }
    $env:Path = (Join-Path $msysPath 'mingw64/bin') + ';' + (Join-Path $msysPath 'usr/bin') + ';' + $previousPath
    $src = Join-Path $outputPath 'src'
    # The absolute output is checked above before make removes generated files.
    & $make -C $src clean
    if ($LASTEXITCODE -ne 0) { throw 'Native LuaJIT cleanup failed.' }
    # Zig's Windows CRT provides the MSVC names for these 64-bit seek functions.
    $flags = '-DLUAJIT_DISABLE_JIT -DLUAJIT_DISABLE_FFI -Dfseeko64=_fseeki64 -Dftello64=_ftelli64'
    & $make -C $src -j4 BUILDMODE=static TARGET_SYS=Windows "XCFLAGS=$flags"
    if ($LASTEXITCODE -ne 0) { throw 'Native LuaJIT build failed.' }
    & (Join-Path $src 'luajit.exe') -e 'assert(jit.status()==false); print(_VERSION, jit.version)'
    if ($LASTEXITCODE -ne 0) { throw 'Native LuaJIT interpreter check failed.' }
    [ordered]@{ source = $sourcePath; flags = $flags;
        librarySha256 = (Get-FileHash -LiteralPath (Join-Path $src 'libluajit.a') -Algorithm SHA256).Hash;
        headerSha256 = (Get-FileHash -LiteralPath (Join-Path $sourcePath 'src/luajit.h') -Algorithm SHA256).Hash
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'native-luajit-build.json') -Encoding utf8
    "Native LuaJIT directory: $src"
} finally {
    $env:Path = $previousPath
    Pop-Location
}
