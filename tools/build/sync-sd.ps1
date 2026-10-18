# Copy a converted MW3DS data pack and the code-only CIA to a 3DS SD card.
# Existing files outside 3ds/mw3ds/data and the named CIA are untouched.
param(
    [string]$SdRoot = '',
    [string]$Data = 'out\data',
    [string]$Cia = '',
    [string]$PackName = '',
    [switch]$Preview,
    [switch]$VerifyAll
)

$ErrorActionPreference = 'Stop'
$project = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (Test-Path -LiteralPath (Join-Path $project 'INTEGRATION_PREVIEW.json')) {
    throw 'Integration review uses a separate Test title. Copy only build/Chaotic-MW3DS-Integration-Test.cia to cias; preserve app saves/settings.'
}
$releaseGate = Join-Path $project $(if ($Preview) { '.tools\goty-preview-verified.json' } else { '.tools\goty-release-verified.json' })
if (-not (Test-Path -LiteralPath $releaseGate -PathType Leaf)) {
    throw $(if ($Preview) { 'Preview checks are incomplete. No MW3DS files will be copied to SD.' }
        else { 'GOTY release checks are incomplete. No MW3DS files will be copied to SD.' })
}
function ProjectPath([string]$value) {
    if ([IO.Path]::IsPathRooted($value)) { return [IO.Path]::GetFullPath($value) }
    return [IO.Path]::GetFullPath((Join-Path $project $value))
}
if (-not $Cia) {
    $Cia = if ($Preview) { 'build\mw3ds-home-preview.cia' } else { 'build\mw3ds.cia' }
}
$sourceData = ProjectPath $Data
$sourceCia = ProjectPath $Cia
if ((Test-Path -LiteralPath (Join-Path (Split-Path -Parent $sourceData) 'INCOMPLETE.txt') -PathType Leaf) -or
    (Test-Path -LiteralPath (Join-Path $sourceData 'INCOMPLETE.txt') -PathType Leaf)) {
    throw 'This pack conversion is incomplete. No SD files were changed.'
}
if ($PackName -and $PackName -cnotmatch '^[A-Za-z0-9_-]{1,48}$') {
    throw 'PackName must be one safe folder name using letters, numbers, underscores or dashes.'
}
if (-not (Test-Path -LiteralPath (Join-Path $sourceData 'game.json') -PathType Leaf)) { throw "Converted data missing: $sourceData" }
if (-not (Test-Path -LiteralPath $sourceCia -PathType Leaf)) { throw "CIA missing: $sourceCia" }
$verified = Get-Content -LiteralPath $releaseGate -Raw | ConvertFrom-Json
if ($Preview -and $verified.kind -ne 'partial-preview') {
    throw 'Preview verification marker is invalid. No SD files were changed.'
}
$gameHash = (Get-FileHash -LiteralPath (Join-Path $sourceData 'game.json') -Algorithm SHA256).Hash
$ciaHash = (Get-FileHash -LiteralPath $sourceCia -Algorithm SHA256).Hash
if ($verified.gameSha256 -ne $gameHash -or $verified.ciaSha256 -ne $ciaHash) {
    throw 'GOTY release verification does not match these build files. No SD files were changed.'
}
if ($Preview) {
    $homeMarker = Join-Path $project 'build\mw3ds-home-preview.json'
    if (-not (Test-Path -LiteralPath $homeMarker -PathType Leaf)) {
        throw 'Private HOME artwork verification is missing. No SD files were changed.'
    }
    $homePreview = Get-Content -LiteralPath $homeMarker -Raw | ConvertFrom-Json
    $banner = Join-Path $project 'build\banner-goty.bnr'
    $icon = Join-Path $project 'build\mw3ds-home.smdh'
    if ($homePreview.privateHomeArtwork -ne $true -or $homePreview.ciaSha256 -ne $ciaHash -or
        -not (Test-Path -LiteralPath $banner -PathType Leaf) -or
        -not (Test-Path -LiteralPath $icon -PathType Leaf) -or
        $homePreview.bannerSha256 -ne (Get-FileHash -LiteralPath $banner -Algorithm SHA256).Hash -or
        $homePreview.iconSha256 -ne (Get-FileHash -LiteralPath $icon -Algorithm SHA256).Hash) {
        throw 'Private HOME artwork does not match this CIA. No SD files were changed.'
    }
    $titleMusic = Join-Path $sourceData 'music\music_special_morrowind_title.snd'
    if (-not (Test-Path -LiteralPath $titleMusic -PathType Leaf)) {
        throw 'In-game title music is missing from the preview data. No SD files were changed.'
    }
    $musicFile = [IO.File]::OpenRead($titleMusic)
    try {
        $header = New-Object byte[] 4
        if ($musicFile.Read($header, 0, 4) -ne 4 -or
            [Text.Encoding]::ASCII.GetString($header) -ne 'SND2' -or $musicFile.Length -lt 1000) {
            throw 'In-game title music has an invalid SND2 header. No SD files were changed.'
        }
    } finally { $musicFile.Dispose() }
}
foreach ($pair in @(@('distantSha256', 'distant.bin'), @('distantStaticsSha256', 'distant_statics.bin'))) {
    $expected = $verified.($pair[0])
    if ($expected) {
        $path = Join-Path $sourceData $pair[1]
        if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
            (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $expected) {
            throw "Verified preview data changed: $($pair[1]). No SD files were changed."
        }
    }
}

if (-not $SdRoot) {
    $cards = @(Get-Volume | Where-Object { $_.DriveLetter -and $_.FileSystemLabel -eq '3DS' -and $_.FileSystemType -eq 'FAT32' })
    if ($cards.Count -ne 1) { throw 'Connect one FAT32 SD card labelled 3DS, or pass -SdRoot.' }
    $SdRoot = "$($cards[0].DriveLetter):\"
}
$sd = [IO.Path]::GetFullPath($SdRoot).TrimEnd('\') + '\'
$drive = [IO.Path]::GetPathRoot($sd)
if ($sd -ne $drive) { throw "-SdRoot must be a drive root: $sd" }
$letter = $drive.Substring(0, 1)
$volume = Get-Volume -DriveLetter $letter
if ($volume.FileSystemLabel -ne '3DS' -or $volume.FileSystemType -ne 'FAT32') {
    throw "The selected drive is not the FAT32 3DS card: $drive"
}
$relativeData = if ($PackName) { "3ds\mw3ds\packs\$PackName\data" } else { '3ds\mw3ds\data' }
$targetData = [IO.Path]::GetFullPath((Join-Path $sd $relativeData))
$ciaName = 'MW3DS-Latest.cia'
$targetCia = [IO.Path]::GetFullPath((Join-Path $sd "cias\$ciaName"))
if (-not $targetData.StartsWith($sd, [StringComparison]::OrdinalIgnoreCase) -or
    -not $targetCia.StartsWith($sd, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe SD destination.' }
New-Item -ItemType Directory -Path $targetData,(Split-Path -Parent $targetCia) -Force | Out-Null

# /E is additive: a new data pack can replace files, while unrelated card data and saves stay in place.
& robocopy $sourceData $targetData /E /FFT /R:2 /W:1 /MT:8 /NJH /NJS /NFL /NDL /NP
if ($LASTEXITCODE -gt 7) { throw "SD data copy failed (robocopy exit $LASTEXITCODE)." }
Copy-Item -LiteralPath $sourceCia -Destination $targetCia -Force

$essential = @('game.json', 'load-order.json', 'distant.bin', 'distant_statics.bin') |
    Where-Object { Test-Path -LiteralPath (Join-Path $sourceData $_) }
foreach ($rel in $essential) {
    $a = (Get-FileHash -LiteralPath (Join-Path $sourceData $rel) -Algorithm SHA256).Hash
    $b = (Get-FileHash -LiteralPath (Join-Path $targetData $rel) -Algorithm SHA256).Hash
    if ($a -ne $b) { throw "SD verification failed: $rel" }
}
if ((Get-FileHash -LiteralPath $sourceCia -Algorithm SHA256).Hash -ne
    (Get-FileHash -LiteralPath $targetCia -Algorithm SHA256).Hash) { throw 'CIA verification failed.' }

if ($VerifyAll) {
    # Preview staging uses junctions for unchanged data directories. Follow them
    # so VerifyAll covers the complete private pack, not only top-level files.
    $files = @(Get-ChildItem -LiteralPath $sourceData -Recurse -FollowSymlink -File)
    foreach ($file in $files) {
        $rel = $file.FullName.Substring($sourceData.Length).TrimStart('\')
        $target = Join-Path $targetData $rel
        if (-not (Test-Path -LiteralPath $target -PathType Leaf)) { throw "SD file missing: $rel" }
        if ((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne
            (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash) { throw "SD hash mismatch: $rel" }
    }
    Write-Host "Verified all $($files.Count) data files."
}
$archiveDir = Join-Path $project ('build\sd-installer-archive-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
& (Join-Path $PSScriptRoot 'keep-latest-installer.ps1') -SdRoot $sd -LatestName $ciaName -ExpectedSha256 $ciaHash -ArchiveDir $archiveDir
Write-Host "SD data: $targetData"
Write-Host "CIA: $targetCia"
exit 0
