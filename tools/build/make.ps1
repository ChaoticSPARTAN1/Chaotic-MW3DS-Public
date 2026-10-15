# Runs make inside the MSYS2 devkitPro environment. Usage: tools\build\make.ps1 [target]
. (Join-Path $PSScriptRoot 'env.ps1')
$env:MSYSTEM = 'MSYS'
# GNU make's rules do not quote spaces in CURDIR. A subst drive keeps a short path inside MSYS2.
$proj = ConvertTo-MsysPath $mwRoot
if ($mwRoot.Contains(' ')) {
    $mapped = (& subst | Where-Object { $_ -match '^M:\\' }) -join ''
    if ($mapped -and $mapped -notmatch ([regex]::Escape($mwRoot) + '$')) {
        throw "Drive M: is mapped elsewhere; free it before building MW3DS."
    }
    if (-not $mapped) { & subst M: $mwRoot }
    if ($LASTEXITCODE -ne 0) { throw 'Could not map drive M: for the build.' }
    $proj = '/m'
}
$tempSetup = ''
if ($env:MW3DS_BUILD_TMP) {
    $tempPath = [IO.Path]::GetFullPath($env:MW3DS_BUILD_TMP)
    if (-not $tempPath.StartsWith($mwRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'MW3DS_BUILD_TMP must be inside this project.'
    }
    New-Item -ItemType Directory -Path $tempPath -Force | Out-Null
    $msysTemp = if ($proj -eq '/m') {
        '/m' + $tempPath.Substring($mwRoot.Length).Replace('\', '/')
    } else { ConvertTo-MsysPath $tempPath }
    $tempSetup = "export TMP='$msysTemp' TEMP='$msysTemp' TMPDIR='$msysTemp' && "
}
& (Join-Path (Get-MwEnv 'MW3DS_MSYS2_DIR' 'your MSYS2 folder') 'usr\bin\bash.exe') -lc "cd '$proj' && $($tempSetup)make -j4 $($args -join ' ') 2>&1"
exit $LASTEXITCODE
