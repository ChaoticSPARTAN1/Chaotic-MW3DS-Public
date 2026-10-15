# Check a source tree or staged release for private Morrowind/mod content.
# A CIA is accepted only when this checkout stamped it as a -NoData build.
param([string]$ReleaseDir = '', [string]$Cia = '')

$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if ($ReleaseDir) {
    $base = (Resolve-Path -LiteralPath $ReleaseDir).Path
    $files = @(Get-ChildItem -LiteralPath $base -File -Recurse | ForEach-Object { $_.FullName.Substring($base.Length).TrimStart('\','/') -replace '\\','/' })
} else {
    $base = $root
    Push-Location $root
    try { $files = @(& git ls-files) } finally { Pop-Location }
}
$forbiddenRoots = @('game-files/', 'data/', 'out/', '.tools/', 'sd/', 'build/romfs/data/')
$forbiddenExt = @('.esp', '.esm', '.bsa', '.omwscripts', '.omwaddon', '.mp3', '.ogg', '.flac', '.mp4', '.avi', '.dds', '.nif', '.kf', '.cel', '.skl', '.ntx', '.bik', '.tex', '.mesh', '.wav')
$bad = @($files | Where-Object {
    $entry = $_.Replace('\','/').ToLowerInvariant()
    ($forbiddenRoots | Where-Object { $entry.StartsWith($_) }).Count -gt 0 -or
    ([IO.Path]::GetExtension($entry) -in $forbiddenExt -and $entry -ne 'tools/build/banner.wav') -or
    ($ReleaseDir -and [IO.Path]::GetExtension($entry) -eq '.png' -and
        $entry -notin @('assets/mw3ds-share-banner.png', 'assets/mw3ds-share-icon-48.png')) -or
    $entry -match '(^|/)(game\.json|game_objects_[0-9]+\.json|load-order\.json|morrowind\.ini|tribunal\.esm|bloodmoon\.esm)$' -or
    $entry -match '(^|/)(cells|meshes|textures|sound|music|video|bookart|splash)/'
})
if ($bad.Count) { throw "Release contains private game/mod data: $($bad -join ', ')" }

# banner.wav is intentionally one second of silent PCM, not game audio.
$banner = Join-Path $base 'tools\build\banner.wav'
if (Test-Path -LiteralPath $banner -PathType Leaf) {
    $bytes = [IO.File]::ReadAllBytes($banner)
    if ($bytes.Length -ne 88244 -or [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -ne 'RIFF') {
        throw 'Share banner audio has changed; regenerate the silent banner before release.'
    }
    for ($i = 44; $i -lt $bytes.Length; $i++) {
        if ($bytes[$i] -ne 0) { throw 'Share banner audio is not silent.' }
    }
}
if ($Cia) {
    $ciaPath = (Resolve-Path -LiteralPath $Cia).Path
    $stampPath = Join-Path $root '.tools\code-only-cia.json'
    if (-not (Test-Path -LiteralPath $stampPath -PathType Leaf)) { throw 'No code-only CIA build stamp; build with make-cia.ps1 -NoData.' }
    $stamp = Get-Content -LiteralPath $stampPath -Raw | ConvertFrom-Json
    if ($stamp.noData -ne $true -or $stamp.ciaSha256 -ne (Get-FileHash -LiteralPath $ciaPath -Algorithm SHA256).Hash) {
        throw 'CIA does not match the verified code-only build.'
    }
    if ((Get-Item -LiteralPath $ciaPath).Length -gt 16MB) { throw 'CIA is unexpectedly large for a code-only build.' }
}
Write-Host "Shareability check passed: $($files.Count) source files; no private game or mod data found."
