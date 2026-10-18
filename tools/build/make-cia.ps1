# Builds build/Chaotic-MW3DS-Integration-Test.cia as an isolated, code-only Test title.
# New 3DS settings: 178MB app memory mode, bounded regular heap, 804MHz CPU, L2 cache.
# Game assets are loaded from sdmc:/3ds/mw3ds/data and never embedded by this branch.
# -NoData is retained for command compatibility and is always enabled here.
# -HomeArtwork uses locally supplied private artwork and banner audio.
# -Data is retained for command compatibility; no data directory is packaged here.
param([switch]$NoData, [switch]$HomeArtwork, [switch]$ReuseHomeBanner, [string]$Data = 'out\data',
      [ValidateRange(1, 65535)][int]$HomeTitleVersion = 4)
$ErrorActionPreference = 'Stop'
if ($HomeArtwork -and -not $NoData) { throw 'Use -HomeArtwork with -NoData for a private SD preview.' }
if ($ReuseHomeBanner -and -not $HomeArtwork) { throw 'Use -ReuseHomeBanner only with -HomeArtwork.' }
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
# This review branch always builds the isolated Test title without game data.
$NoData = $true
. (Join-Path $PSScriptRoot 'env.ps1')
Set-Location $root
$stage = [IO.Path]::GetFullPath((Join-Path $root 'build\romfs\data'))
$build = [IO.Path]::GetFullPath((Join-Path $root 'build'))
if (-not $stage.StartsWith($build + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw "Unsafe RomFS staging path: $stage"
}
$makeOut = & (Join-Path $PSScriptRoot 'make.ps1')
$makeCode = $LASTEXITCODE
$makeOut | Select-String -Pattern 'error|warning' | ForEach-Object Line
if ($makeCode -ne 0) {
    "make failed (exit code $makeCode). Last lines of its output:"
    $makeOut | Select-Object -Last 30
    exit 1
}

New-Item -ItemType Directory -Path (Join-Path $build 'romfs') -Force | Out-Null
if ($NoData) {
    Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
} else {
    robocopy (Join-Path $root $Data) $stage /MIR /NJH /NJS /NFL /NDL /NP | Out-Null
}
$defs = @{
    APP_TITLE = 'MW3DSTST'; APP_PRODUCT_CODE = 'CTR-P-MW3T'; APP_UNIQUE_ID = '0xF3D51'
    APP_ROMFS = 'build/romfs'; APP_CATEGORY = 'Application'; APP_USE_ON_SD = 'true'; APP_ENCRYPTED = 'false'
    APP_MEMORY_TYPE = 'Application'; APP_SYSTEM_MODE = '64MB'; APP_SYSTEM_MODE_EXT = '178MB'
    APP_CPU_SPEED = '804MHz'; APP_ENABLE_L2_CACHE = 'true'; APP_VERSION_MAJOR = '0'
}
$bannerPath = 'build\neutral-banner.bnr'
if (-not $HomeArtwork) {
    & python (Join-Path $PSScriptRoot 'make-neutral-banner.py')
    if ($LASTEXITCODE -ne 0) { throw 'Neutral banner generation failed.' }
    $neutralTool = Join-Path $root '.tools\bannertool\windows-x86_64\bannertool.exe'
    if (-not (Test-Path -LiteralPath $neutralTool)) {
        $neutralTool = Join-Path (Get-MwEnv 'MW3DS_CTR_TOOLS_DIR' 'the folder with bannertool.exe') 'bannertool.exe'
    }
    if (-not (Test-Path -LiteralPath $neutralTool)) { throw 'Install bannertool in .tools/bannertool/windows-x86_64/ or MW3DS_CTR_TOOLS_DIR.' }
    & $neutralTool makebanner -i 'build/neutral-banner.png' -a 'build/neutral-banner.wav' -o $bannerPath
    if ($LASTEXITCODE -ne 0) { throw 'Neutral banner build failed.' }
}
$iconPath = 'mw3ds.smdh'
$ciaPath = 'build\Chaotic-MW3DS-Integration-Test.cia'
$bannerTool = Join-Path $root '.tools\bannertool\windows-x86_64\bannertool.exe'
$bannerMusic = Join-Path $root 'game-files\Data Files\Music\Special\morrowind title.mp3'
if ($HomeArtwork) {
    if (-not (Test-Path -LiteralPath $bannerTool -PathType Leaf)) { throw 'HOME banner tool missing.' }
    if ($ReuseHomeBanner) {
        $existingBanner = Join-Path $root 'build\banner-goty.bnr'
        if (-not (Test-Path -LiteralPath $existingBanner -PathType Leaf)) { throw 'Private HOME banner missing.' }
        $bytes = [IO.File]::ReadAllBytes($existingBanner)
        if ($bytes.Length -lt 1000 -or [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -ne 'CBMD') {
            throw 'Private HOME banner has an invalid CBMD header.'
        }
    } else {
        if (-not (Test-Path -LiteralPath $bannerMusic -PathType Leaf)) { throw 'Private Morrowind title music missing.' }
        $null = Get-Command ffmpeg -ErrorAction Stop
        & (Join-Path $PSScriptRoot 'make-banner.ps1') | Out-Host
        if ($LASTEXITCODE -ne 0) { throw 'Private HOME banner build failed.' }
    }
    $bannerPath = 'build\banner-goty.bnr'
    $iconPath = 'build\mw3ds-home.smdh'
    & $bannerTool makesmdh -s 'Chaotic MW3DS Test' -l 'Isolated upstream integration test' -p 'Chaotic MW3DS' `
        -f 'visible,allow3d,recordusage,extendedbanner' -i 'assets\mw3ds-home-icon-48.png' -o $iconPath
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $iconPath -PathType Leaf)) {
        throw 'Private HOME icon build failed.'
    }
} elseif (-not $NoData -and (Test-Path -LiteralPath $bannerTool -PathType Leaf) -and
    (Test-Path -LiteralPath $bannerMusic -PathType Leaf) -and
    (Get-Command ffmpeg -ErrorAction SilentlyContinue)) {
    & (Join-Path $PSScriptRoot 'make-banner.ps1') | Out-Host
    $bannerPath = 'build\banner-goty.bnr'
}
$args = @('-f', 'cia', '-o', $ciaPath, '-elf', 'mw3ds.elf', '-rsf', 'tools\build\mw3ds.rsf',
          '-icon', $iconPath, '-banner', $bannerPath, '-exefslogo', '-target', 't')
$args += @('-ver', "$HomeTitleVersion")
foreach ($k in $defs.Keys) { $args += "-D$k=$($defs[$k])" }
& (Join-Path (Get-MwEnv 'MW3DS_CTR_TOOLS_DIR' 'the folder with makerom.exe') 'makerom.exe') @args
$makeromCode = $LASTEXITCODE
# The staged copy of the data is only makerom's input: packed into the CIA, it would be a third 1 GB copy on disk
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
if ($makeromCode -ne 0) { "makerom failed"; exit 1 }
$cia = Get-Item $ciaPath
if ($NoData -and -not $HomeArtwork) {
    $stamp = Join-Path $root '.tools\code-only-cia.json'
    New-Item -ItemType Directory -Path (Split-Path -Parent $stamp) -Force | Out-Null
    @{ ciaSha256 = (Get-FileHash -LiteralPath $cia.FullName -Algorithm SHA256).Hash; noData = $true } |
        ConvertTo-Json | Set-Content -LiteralPath $stamp -Encoding UTF8
} elseif (-not $HomeArtwork) {
    Remove-Item -LiteralPath (Join-Path $root '.tools\code-only-cia.json') -Force -ErrorAction SilentlyContinue
}
if ($HomeArtwork) {
    & python (Join-Path $PSScriptRoot 'check-home-banner.py') --banner $bannerPath --icon $iconPath --cia $cia.FullName
    if ($LASTEXITCODE -ne 0) { throw 'Packaged HOME banner verification failed.' }
    @{ ciaSha256 = (Get-FileHash -LiteralPath $cia.FullName -Algorithm SHA256).Hash
       bannerSha256 = (Get-FileHash -LiteralPath (Join-Path $root $bannerPath) -Algorithm SHA256).Hash
       iconSha256 = (Get-FileHash -LiteralPath (Join-Path $root $iconPath) -Algorithm SHA256).Hash
       privateHomeArtwork = $true; titleVersion = $HomeTitleVersion } | ConvertTo-Json |
        Set-Content -LiteralPath (Join-Path $root 'build\mw3ds-home-preview.json') -Encoding UTF8
}
"built $($cia.FullName) ($([math]::Round($cia.Length / 1MB, 1)) MB)"
