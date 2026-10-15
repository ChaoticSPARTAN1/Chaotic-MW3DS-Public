param(
    [Parameter(Mandatory=$true)][string]$MorrowindBsa
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$archive = (Resolve-Path -LiteralPath $MorrowindBsa).Path
$theme = Join-Path $PSScriptRoot 'theme'
python (Join-Path $PSScriptRoot 'theme_assets.py') $archive --out $theme
if ($LASTEXITCODE -ne 0) { throw 'Could not extract the Morrowind UI trim.' }

$output = Join-Path $repo 'build\remote-assist-portable'
$work = Join-Path $repo 'build\pyinstaller-remote-assist'
$spec = Join-Path $repo 'build'
New-Item -ItemType Directory -Force -Path $output, $work, $spec | Out-Null
$assets = @('viewer.html', 'viewer.js', 'viewer.css')
$args = @('run', '--with', 'pyinstaller', 'python', '-m', 'PyInstaller',
    '--onefile', '--noconfirm', '--name', 'MW3DS-Remote-QA',
    '--distpath', $output, '--workpath', $work, '--specpath', $spec)
foreach ($file in $assets) { $args += @('--add-data', "$(Join-Path $PSScriptRoot $file);.") }
foreach ($file in @('menu-frame.png', 'menu-head.png')) {
    $args += @('--add-data', "$(Join-Path $theme $file);theme")
}
$args += (Join-Path $PSScriptRoot 'receiver.py')
& uv @args
if ($LASTEXITCODE -ne 0) { throw 'Portable receiver build failed.' }

@'
@echo off
setlocal
set /p PC_IP=This Windows PC's private IPv4 address (for example 192.168.1.8):
MW3DS-Remote-QA.exe setup --host "%PC_IP%" --session --reverse
echo Copy local\receiver.cfg to the SD card at 3ds\mw3ds\bug-it\receiver.cfg.
pause
'@ | Set-Content -Encoding ASCII (Join-Path $output 'Setup Pairing.cmd')
@'
@echo off
setlocal
set /p DS_IP=3DS private IPv4 address shown in Options - Bug It / PC Link:
MW3DS-Remote-QA.exe serve --reverse-host "%DS_IP%" --viewer-lan
pause
'@ | Set-Content -Encoding ASCII (Join-Path $output 'Start Viewer.cmd')
@'
MW3DS Remote QA for Windows

1. On a new PC, run Setup Pairing.cmd. Copy local\receiver.cfg to
   3ds\mw3ds\bug-it\receiver.cfg on the 3DS SD card. The secret stays in
   local\ and on that card. Use the current MW3DS build on the 3DS.
2. Boot the game and open Options > Bug It / PC Link. Tap Connect to PC if
   the page says OFFLINE, then read its 3DS IP.
3. Run Start Viewer.cmd and enter that IP. Open the PC URL printed there.
   A phone or tablet on the same private Wi-Fi can open the printed LAN URL
   and enter the six-digit pairing code shown in this Windows window.
4. Click Live preview and Enable sound in the browser. Controller control
   remains off until you enable it separately. Press physical START+SELECT
   on the 3DS to end a remote session immediately.

Copy this entire folder, including local\, to move an existing pairing to
another trusted Windows PC. local\ contains a private key, queue and
captures; do not share it. A new PC can also run Setup Pairing.cmd to create
a new key and recopy receiver.cfg. Phone/tablet browsers need inbound access
to this PC's viewer port (default 38764) on the private Wi-Fi; allow Windows
Firewall's private-network prompt if necessary. Do not expose the port to
the Internet. The viewer reports measured FPS; 24 FPS is a target and still
requires verification on the updated 3DS build.
'@ | Set-Content -Encoding UTF8 (Join-Path $output 'README.txt')

Write-Host "Portable folder: $output"
