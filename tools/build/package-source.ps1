# Stage a source-only preview from tracked files. Never include local game data.
param([string]$Destination = '')

$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (-not $Destination) { $Destination = Join-Path $root '.tools\releases' }
$output = [IO.Path]::GetFullPath($Destination)
New-Item -ItemType Directory -Path $output -Force | Out-Null

Push-Location $root
try {
    $dirty = @(& git status --porcelain --untracked-files=no)
    if ($LASTEXITCODE -ne 0 -or $dirty.Count) {
        throw 'Commit or revert tracked changes before packaging so the archive matches its revision.'
    }
    $revision = (& git rev-parse --short=12 HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $revision) { throw 'Git revision unavailable.' }
    $name = "mw3ds-source-$revision"
    $stage = Join-Path $output $name
    $zip = Join-Path $output "$name.zip"
    if ((Test-Path -LiteralPath $stage) -or (Test-Path -LiteralPath $zip)) {
        throw "Release preview already exists: $name. Choose a new destination."
    }
    New-Item -ItemType Directory -Path $stage | Out-Null
    $files = @(& git ls-files)
    if ($LASTEXITCODE -ne 0) { throw 'Could not list tracked files.' }
    $topFiles = @('.env.example', '.gitignore', 'CONTRIBUTING.md', 'Create-MW3DS-Pack.cmd',
        'E2E-HANDOFF.md', 'LICENSE', 'Makefile', 'README.md', 'requirements.txt')
    $allowed = @($files | Where-Object {
        $entry = $_.Replace('\', '/')
        ($entry -in $topFiles) -or
        $entry.StartsWith('source/') -or $entry.StartsWith('include/') -or
        $entry.StartsWith('spec/') -or $entry.StartsWith('third_party/') -or
        $entry.StartsWith('tools/') -or $entry.StartsWith('assets/mw3ds-share-')
    } | Where-Object { $_ -ne 'tools/build/banner.png' })
    foreach ($entry in $allowed) {
        if ([IO.Path]::IsPathRooted($entry) -or $entry.Contains('..')) { throw "Unsafe tracked path: $entry" }
        $source = Join-Path $root $entry
        $target = Join-Path $stage $entry
        if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Tracked file missing: $entry" }
        if (((Get-Item -LiteralPath $source).Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            throw "Tracked link cannot be packaged: $entry"
        }
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $source -Destination $target
    }
    & (Join-Path $PSScriptRoot 'check-shareable.ps1') -ReleaseDir $stage
    if ($LASTEXITCODE -ne 0) { throw 'Shareability check failed.' }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip,
        [IO.Compression.CompressionLevel]::Optimal, $false)
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
    Write-Host "Source-only preview: $zip"
    Write-Host "Files: $($allowed.Count); SHA256: $hash"
    Write-Host 'No private game data or converted SD packs were included.'
} finally {
    Pop-Location
}
