# Keep one verified MW3DS installer on SD; archive matching older titles on PC.
param(
    [Parameter(Mandatory = $true)][string]$SdRoot,
    [Parameter(Mandatory = $true)][string]$LatestName,
    [Parameter(Mandatory = $true)][string]$ExpectedSha256,
    [Parameter(Mandatory = $true)][string]$ArchiveDir
)
$ErrorActionPreference = 'Stop'
$sd = [IO.Path]::GetFullPath($SdRoot).TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
$volume = Get-Volume -DriveLetter ([IO.Path]::GetPathRoot($sd).Substring(0,1))
if ($volume.FileSystemLabel -ne '3DS' -or $volume.FileSystemType -ne 'FAT32') { throw 'Expected the FAT32 3DS card.' }
if ([IO.Path]::GetFileName($LatestName) -ne $LatestName -or [IO.Path]::GetExtension($LatestName) -ine '.cia') { throw 'LatestName must be one CIA filename.' }
$latest = [IO.Path]::GetFullPath((Join-Path $sd "cias/$LatestName"))
$archive = [IO.Path]::GetFullPath($ArchiveDir).TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
if ($archive.StartsWith($sd, [StringComparison]::OrdinalIgnoreCase)) { throw 'Installer backups must be outside the SD card.' }
if ((Get-FileHash -LiteralPath $latest -Algorithm SHA256).Hash -ine $ExpectedSha256) { throw 'Latest installer hash does not match; nothing removed.' }

function Read-MwTitleId([string]$path) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($path))
    try {
        $offset = 0L
        foreach ($position in @(0,8,12,16)) {
            $reader.BaseStream.Position = $position
            $size = [long]$reader.ReadUInt32()
            $offset += (($size + 63) -band -64L)
        }
        if ($offset + 288 -gt $reader.BaseStream.Length) { return '' }
        $reader.BaseStream.Position = $offset + 256
        if ([Text.Encoding]::ASCII.GetString($reader.ReadBytes(4)) -ne 'NCCH') { return '' }
        $reader.BaseStream.Position = $offset + 280
        return $reader.ReadUInt64().ToString('X16')
    } catch { return '' } finally { $reader.Dispose() }
}
if ((Read-MwTitleId $latest) -ne '000400000F3D5000') { throw 'Latest installer is not the MW3DS title; nothing removed.' }
$save = Join-Path $sd '3ds/mw3ds/save.json'
$saveHash = if (Test-Path -LiteralPath $save) { (Get-FileHash -LiteralPath $save -Algorithm SHA256).Hash } else { $null }
$files = @(Get-ChildItem -LiteralPath (Join-Path $sd 'cias') -File -Recurse -Filter '*.cia')
$files += @(Get-ChildItem -LiteralPath $sd -File -Filter '*.cia')
$older = @($files | Where-Object { $_.FullName -ine $latest -and (Read-MwTitleId $_.FullName) -eq '000400000F3D5000' })
New-Item -ItemType Directory -Path $archive -Force | Out-Null
$records = @()
foreach ($file in $older) {
    $resolved = (Resolve-Path -LiteralPath $file.FullName).Path
    if (-not $resolved.StartsWith($sd, [StringComparison]::OrdinalIgnoreCase)) { throw 'Installer path escaped the SD root.' }
    $relative = $resolved.Substring($sd.Length)
    $backup = [IO.Path]::GetFullPath((Join-Path $archive $relative))
    if (-not $backup.StartsWith($archive, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe archive path.' }
    $hash = (Get-FileHash -LiteralPath $resolved -Algorithm SHA256).Hash
    New-Item -ItemType Directory -Path (Split-Path -Parent $backup) -Force | Out-Null
    Copy-Item -LiteralPath $resolved -Destination $backup -Force
    if ((Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash -ne $hash) { throw "Archive verification failed: $relative" }
    $records += [ordered]@{ path=$resolved; relative=$relative; archive=$backup; sha256=$hash; bytes=$file.Length }
    Write-Output "Archived: $relative"
}
# Every backup is verified before the first removal. Only individual CIA files
# with this title ID are removed; application saves and data are never targets.
foreach ($record in $records) {
    $resolved = (Resolve-Path -LiteralPath $record.path).Path
    if (-not $resolved.StartsWith($sd, [StringComparison]::OrdinalIgnoreCase) -or $resolved -ieq $latest) { throw 'Unsafe cleanup target.' }
    if ((Get-FileHash -LiteralPath $resolved -Algorithm SHA256).Hash -ne $record.sha256) { throw 'Installer changed during cleanup.' }
    Remove-Item -LiteralPath $resolved -Force
}
if ((Get-FileHash -LiteralPath $latest -Algorithm SHA256).Hash -ine $ExpectedSha256) { throw 'Latest installer changed during cleanup.' }
if ($saveHash -and (Get-FileHash -LiteralPath $save -Algorithm SHA256).Hash -ne $saveHash) { throw 'Save changed during cleanup.' }
$remaining = @($files | Where-Object { Test-Path -LiteralPath $_.FullName } | Where-Object { (Read-MwTitleId $_.FullName) -eq '000400000F3D5000' })
if ($remaining.Count -ne 1 -or $remaining[0].FullName -ine $latest) { throw 'Expected exactly one MW3DS installer after cleanup.' }
[ordered]@{ passed=$true; latest=$latest; sha256=$ExpectedSha256; removed=$records; saveUnchanged=$true; unrelatedTitlesPreserved=$true } |
    ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $archive 'result.json') -Encoding utf8
Write-Output "Kept one MW3DS installer: $LatestName"
