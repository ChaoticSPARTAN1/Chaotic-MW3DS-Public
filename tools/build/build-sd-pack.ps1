# Convert a dependency-ordered TES3 plugin list into MW3DS SD data.
# Raw ESP/ESM files are converted on the PC; the installed code-only CIA reads
# the resulting data from sdmc:/3ds/mw3ds/data without rebuilding the CIA.
param(
    [Parameter(Mandatory = $true)][string]$Manifest,
    [Parameter(Mandatory = $true)][string]$GameDir,
    [string]$Stage = '.tools\plugin-stage',
    [string]$Out = 'out\data',
    [string]$PythonExe = '',
    [switch]$BuildCodeCia,
    [switch]$ModularEsps
)

$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$python = if ($PythonExe) { $PythonExe } elseif (Test-Path -LiteralPath (Join-Path $root '.venv\Scripts\python.exe')) {
    Join-Path $root '.venv\Scripts\python.exe'
} else { (Get-Command python -ErrorAction Stop).Source }
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) { throw "Python executable missing: $python" }
$manifestPath = (Resolve-Path -LiteralPath $Manifest).Path
$gamePath = (Resolve-Path -LiteralPath $GameDir).Path
$stagePath = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($Stage)) { $Stage } else { Join-Path $root $Stage }))
$outPath = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }))
if ($stagePath -eq $gamePath -or $outPath -eq $gamePath -or $outPath -eq $stagePath) {
    throw 'Stage, output, and source game must be separate.'
}

Push-Location $root
try {
    & $python tools\convert\prepare_plugins.py --manifest $manifestPath --base $gamePath --out $stagePath
    if ($LASTEXITCODE -ne 0) { throw 'Plugin staging failed. Check the listed masters and load order.' }
    $env:MW3DS_MORROWIND_DIR = $stagePath
    $env:MW3DS_OUT = $outPath
    $overlays = @(Get-Content -LiteralPath (Join-Path $stagePath 'asset-overlays.json') -Raw | ConvertFrom-Json)
    $env:MW3DS_OVERLAY_DIRS = $overlays -join ';'
    $profile = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    if ($null -ne $profile.modular_esps -and $profile.modular_esps -isnot [bool]) { throw 'Manifest modular_esps must be true or false.' }
    $modular = if ($PSBoundParameters.ContainsKey('ModularEsps')) { [bool]$ModularEsps } else { $profile.modular_esps -eq $true }
    $levelArgs = @('--world')
    if ($modular) { $levelArgs += '--modular-esps' }
    & $python -u tools\convert\level.py @levelArgs
    if ($LASTEXITCODE -ne 0) { throw 'Game conversion failed.' }
    Copy-Item -LiteralPath (Join-Path $stagePath 'load-order.json') -Destination (Join-Path $outPath 'load-order.json') -Force
    if ($profile.lua_order -and $profile.lua_order.Count -gt 0) {
        & $python tools\convert\stage_lua.py --manifest $manifestPath --out $outPath
        if ($LASTEXITCODE -ne 0) { throw 'OpenMW Lua source staging failed.' }
    }
    $questRoots = @((Join-Path $gamePath 'Data Files')) + @($overlays | Where-Object { $_ })
    if ($profile.mods_dir) {
        $modsPath = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($profile.mods_dir)) {
            $profile.mods_dir
        } else { Join-Path (Split-Path $manifestPath -Parent) $profile.mods_dir }))
        $questRoots += @($modsPath, (Join-Path $modsPath 'Data Files'))
    }
    $compassLocations = Join-Path $outPath 'lua\scripts\skyrim_compass\map_markers.lua'
    if (Test-Path -LiteralPath $compassLocations -PathType Leaf) {
        $compassArgs = @($compassLocations, (Join-Path $outPath 'location-styles.tsv'))
        foreach ($assetRoot in $questRoots) {
            $iconRoot = Join-Path $assetRoot 'Textures\icons\skyrim_compass'
            if (Test-Path -LiteralPath (Join-Path $iconRoot 'loc_settlement.dds') -PathType Leaf) {
                $compassArgs += @('--icons', $iconRoot)
                break
            }
        }
        & $python tools\convert\location_styles.py @compassArgs
        if ($LASTEXITCODE -ne 0) { throw 'Native compass location/artwork conversion failed.' }
    }
    foreach ($assetRoot in $questRoots) {
        $questData = Join-Path $assetRoot 'questData'
        if ((Test-Path -LiteralPath (Join-Path $questData 'info.yaml')) -and
            (Test-Path -LiteralPath (Join-Path $questData 'quests.yaml')) -and
            (Test-Path -LiteralPath (Join-Path $questData 'questObjects.yaml'))) {
            & $python tools\convert\quest_targets.py --quest-data $questData --out (Join-Path $outPath 'quest-targets.tsv')
            if ($LASTEXITCODE -ne 0) { throw 'Native quest target conversion failed.' }
            break
        }
    }
    if ($BuildCodeCia) {
        & tools\build\make-cia.ps1 -NoData
        if ($LASTEXITCODE -ne 0) { throw 'Code-only CIA build failed.' }
    }
    Write-Host "SD data ready: $outPath"
    Write-Host 'PC build complete. SD transfer is gated by release verification.'
} finally {
    Pop-Location
}
