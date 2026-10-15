# Generate a private HOME Menu banner using this machine's own Morrowind music.
# The audio excerpt and .bnr are build artifacts; neither belongs in source control.
param()

$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$image = Join-Path $root 'assets\mw3ds-home-banner-256.png'
$music = Join-Path $root 'game-files\Data Files\Music\Special\morrowind title.mp3'
$tool = Join-Path $root '.tools\bannertool\windows-x86_64\bannertool.exe'
$audio = Join-Path $root '.tools\mw3ds-home-banner.wav'
$banner = Join-Path $root 'build\banner-goty.bnr'
if (-not (Test-Path -LiteralPath $image -PathType Leaf)) { throw "Banner image missing: $image" }
if (-not (Test-Path -LiteralPath $music -PathType Leaf)) { throw "Morrowind title music missing: $music" }
if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Banner tool missing: $tool" }
$ffmpeg = (Get-Command ffmpeg -ErrorAction Stop).Source
New-Item -ItemType Directory -Path (Split-Path -Parent $audio),(Split-Path -Parent $banner) -Force | Out-Null
$melodyStart = 7.0 # User-selected starting point in the main title theme.
$clipSeconds = 2.9 # Leave headroom below HOME's 3-second limit.
# Reset timestamps after trimming, so the fade applies to the clip itself.
# An output -ss after -i applies after audio filters: fading at 2.65 then seeking
# to 7 seconds exports silence, even though the source music is audible.
& $ffmpeg -hide_banner -loglevel error -y -i $music -t $clipSeconds `
    -af "atrim=start=$($melodyStart):duration=$($clipSeconds),asetpts=PTS-STARTPTS,volume=1.8,afade=t=in:st=0:d=0.05,afade=t=out:st=2.65:d=0.25" `
    -ar 22050 -ac 2 -c:a pcm_s16le $audio
if ($LASTEXITCODE -ne 0) { throw 'Could not create the short HOME Menu music excerpt.' }
$duration = (& ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 $audio) -as [double]
if ($LASTEXITCODE -ne 0 -or $duration -lt 2.89 -or $duration -gt 2.91) {
    throw "HOME Menu music excerpt has an invalid duration: $duration seconds."
}
& $tool makebanner -i $image -a $audio -o $banner
if ($LASTEXITCODE -ne 0) { throw 'Could not create the HOME Menu banner.' }
$bytes = [IO.File]::ReadAllBytes($banner)
if ($bytes.Length -lt 1000 -or [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -ne 'CBMD') {
    throw 'Banner output has an invalid CBMD header.'
}
Write-Output $banner
