# Builds build\mw3ds.cia with the converted game data packed into its RomFS.
# -HomeArtwork writes build\mw3ds-home-preview.cia separately for private SD testing.
# New 3DS settings: 178MB app memory mode, bounded regular heap, 804MHz CPU, L2 cache.
#   -NoData   the program only (~2 MB): the game reads its data from sdmc:/3ds/mw3ds/data
#             (the whole island copied there by card reader); no Wi-Fi update checks either
#   -HomeArtwork  use the private HOME Menu icon, banner and title music in a separate CIA
#   -Data out\world  pack that data (default out\data, the Balmora area)
param([switch]$NoData, [switch]$HomeArtwork, [switch]$ReuseHomeBanner, [string]$Data = 'out\data',
      [ValidateRange(1, 65535)][int]$HomeTitleVersion = 2)
$ErrorActionPreference = 'Stop'
if ($HomeArtwork -and -not $NoData) { throw 'Use -HomeArtwork with -NoData for a private SD preview.' }
if ($ReuseHomeBanner -and -not $HomeArtwork) { throw 'Use -ReuseHomeBanner only with -HomeArtwork.' }
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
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

if ($NoData) {
    Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
} else {
    robocopy (Join-Path $root $Data) $stage /MIR /NJH /NJS /NFL /NDL /NP | Out-Null
}
$defs = @{
    APP_TITLE = 'MW3DS'; APP_PRODUCT_CODE = 'CTR-P-MW3D'; APP_UNIQUE_ID = '0xF3D50'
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
$ciaPath = if ($HomeArtwork) { 'build\mw3ds-home-preview.cia' } else { 'build\mw3ds.cia' }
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
    & $bannerTool makesmdh -s 'MW3DS' -l 'Morrowind on New 3DS' -p 'MW3DS' `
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
if ($HomeArtwork) { $args += @('-ver', "$HomeTitleVersion") }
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
