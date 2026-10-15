# Build a pinned LuaJIT interpreter-only library for New 3DS (ARMv6K).
# The JIT and FFI are disabled. LuaJIT's upstream MIT license stays in the checkout.
param([switch]$Check)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'env.ps1')
$source = Join-Path $mwRoot '.tools\luajit-src'
$archive = Join-Path $source 'src\libluajit.a'
$commit = 'c6ffc141a8762b41703f9287d63d93622a13dd8f'
$bash = Join-Path (Get-MwEnv 'MW3DS_MSYS2_DIR' 'your MSYS2 installation') 'usr\bin\bash.exe'
if (-not (Test-Path -LiteralPath $bash -PathType Leaf)) { throw "MSYS2 bash missing: $bash" }
if ($Check) {
    if (-not (Test-Path -LiteralPath $archive -PathType Leaf)) { throw 'LuaJIT ARM library missing; run setup-luajit.ps1.' }
    $actual = (& git -C $source rev-parse HEAD).Trim()
    if ($actual -ne $commit) { throw "LuaJIT source revision differs: $actual" }
    Write-Host "LuaJIT ARM library ready: $archive"
    exit 0
}
if (-not (Test-Path -LiteralPath (Join-Path $source '.git'))) {
    New-Item -ItemType Directory -Path (Split-Path -Parent $source) -Force | Out-Null
    & git clone https://luajit.org/git/luajit.git $source
    if ($LASTEXITCODE -ne 0) { throw 'Could not clone LuaJIT source.' }
}
$actual = (& git -C $source rev-parse HEAD).Trim()
if ($actual -ne $commit) {
    & git -C $source checkout --detach $commit
    if ($LASTEXITCODE -ne 0) { throw "LuaJIT revision $commit is unavailable." }
}
$mapped = (& subst | Where-Object { $_ -match '^M:\\' }) -join ''
if ($mapped -and $mapped -notmatch ([regex]::Escape($mwRoot) + '$')) {
    throw 'Drive M: is mapped elsewhere; free it before building MW3DS.'
}
if (-not $mapped) { & subst M: $mwRoot }
if ($LASTEXITCODE -ne 0) { throw 'Could not map drive M: for LuaJIT build.' }
$script = @'
set -e
pacman -S --needed --noconfirm mingw-w64-i686-gcc
export PATH=/mingw32/bin:/ucrt64/bin:$PATH
cd /m/.tools/luajit-src/src
make clean >/dev/null
make -j4 libluajit.a HOST_CC=/mingw32/bin/gcc CROSS=/opt/devkitpro/devkitARM/bin/arm-none-eabi- TARGET_SYS=Other TARGET_FLAGS='-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft' XCFLAGS='-DLUAJIT_DISABLE_JIT -DLUAJIT_DISABLE_FFI -DLUAJIT_ENABLE_LUA52COMPAT -DLUAJIT_USE_SYSMALLOC -DLJ_TARGET_CONSOLE=1 -DLUAJIT_SECURITY_PRNG=0'
'@
& $bash -lc $script
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $archive -PathType Leaf)) {
    throw 'LuaJIT cross build failed.'
}
Write-Host "LuaJIT ARM library ready: $archive"
