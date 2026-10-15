# Remote Assist for a local 3DS QA session

Two local connection modes are available. **PC-initiated** mode lets the PC
connect to the 3DS without an inbound Windows firewall rule. The original
3DS-initiated mode is also available for networks where the PC receiver is
allowed. Neither mode opens an Internet service. A random 256-bit pairing
secret is stored in a private SD file and in `tools/remote_assist/local/`, which
Git ignores. Reports and screen captures are saved under the ignored
`local/captures/` folder.

## Prepare one test session

On the PC, find its private IPv4 address. The PC can be wired while the 3DS uses
Wi-Fi, provided both are on the same trusted LAN. For PC-initiated mode:

```powershell
python tools/remote_assist/receiver.py setup --host 192.168.x.y --session --reverse
```

Copy `tools/remote_assist/local/receiver.cfg` to
`sdmc:/3ds/mw3ds/bug-it/receiver.cfg`. The 3DS consumes `session=on` at the
start of the game and writes `session=off` to its card, so a reboot starts with
remote control disabled. For another test with the same paired PC, open
**Options → Bug It / PC Link** and tap **Connect to PC**. Copy a new config only
when pairing a different PC or replacing the pairing secret. Read the 3DS
address shown there. Then start the PC viewer and bridge:

```powershell
python tools/remote_assist/receiver.py serve --reverse-host 192.168.x.z
```

If the PC receiver folder was lost but the original SD card still has
`receiver.cfg`, restore the matching key without replacing the card config:

```powershell
python tools/remote_assist/receiver.py recover 'D:\3ds\mw3ds\bug-it\receiver.cfg'
```

Use the card's actual drive letter. Recovery refuses to replace a different
key already present in `local/`. It arms the PC receiver only; the SD config
stays unchanged and the 3DS still needs **Connect to PC** for the current boot.
Do not paste or commit the config or key.

Replace `192.168.x.y` with the PC address and `192.168.x.z` with the 3DS
address. Do not copy another tester's token or config; each PC generates its own.
The updated 3DS accepts a PC on the same private LAN only when it proves
possession of the shared secret with HMAC-SHA256 over a fresh random challenge.
This lets the paired receiver folder move to another Windows PC. The pairing
secret does not cross the LAN.
The PC makes all LAN connections, so this mode needs no inbound PC firewall
change. It requires a 3DS build with PC-initiated mode support.

For the original 3DS-initiated mode, omit `--reverse`, run `serve` without
`--reverse-host`, and allow the receiver's TCP port on the private network if
the PC firewall requires it. Omit `--session` for manual Bug It transfer only
in this original mode.

Keep the PC process open while testing; stop it with Ctrl+C. On the 3DS, hold
physical START+SELECT to end the remote session immediately. Any physical
button press cancels a queued input sequence. The 3DS **Connect to PC** button
can start another session after that stop. The PC viewer is bound to
`127.0.0.1`, so only someone at that PC can open it.

The in-game page shows link state and an activity log. **Connect to PC** arms
the current boot using the paired SD settings; **Disconnect PC** closes the
3DS listener and stops remote input. Both leave the next boot disabled. In
PC-initiated mode, **Show 3DS address** displays the address for
`--reverse-host` while the link is enabled; **Change paired PC** is available while
disconnected. In the original mode, **Test PC** contacts the receiver and
**Change PC address** is available while disconnected.
If the page says **PC: not paired**, set up and copy `receiver.cfg` first.
**Save Bug It report** saves a report and screenshot on SD and queues transfer
when connected. **Unstuck** moves the player to the current cell's entry after
a second confirmation tap.

The receiver also serves a visual PC viewer at
`http://127.0.0.1:38764/` on the PC running `serve`. It displays both 3DS
screens, shows command results, and offers screenshot, button, movement, and
console controls. A full screenshot is a lossless 400x480 BMP containing the
400x240 top screen and centered 320x240 bottom screen, saved on both the SD card
and PC. The optional live preview requests smaller 200x240 frames at a selected
limit of one, two, three, five, eight, twelve, or twenty-four per second. Frames stay in receiver
memory instead of being written repeatedly to SD. The viewer shows its measured delivery
rate; the 3DS may deliver fewer distinct frames when rendering or Wi-Fi is busy.
The updated 3DS build sends previews as compressed RGB565 to reduce Wi-Fi
transfer time; the receiver restores them to a BMP for the browser. Full bug
screenshots keep their original color and resolution. A selected rate is a
request target, not a promise that game rendering and the Wi-Fi link can supply it.
The paired receiver and newer game build reuse one authenticated socket for
preview frames, with a distinct message counter in each command signature.
Full captures and command results still close after the PC receives them.
The updated build also captures the DSP's mixed output into the preview packets.
Click **Enable sound** in the viewer to hear it; the browser starts muted and
needs that click to unlock audio. Audio is mono PCM at 16,364 Hz. The receiver
keeps recent audio chunks so a browser poll can play every chunk it missed,
up to half a second; longer Wi-Fi stalls can still cause audible gaps. Azahar without
DSP firmware cannot exercise this capture path; physical New 3DS audio and
24 FPS delivery still require a fresh CIA on the device.
The 3DS waits for the PC to finish reading each reverse transfer before closing
the socket. This addresses the observed dropped tail of command results and
captures; physical verification requires the updated CIA on the device.

**Disconnect** pauses PC command, controller, and preview delivery without
changing the SD configuration. The 3DS can still upload a manual Bug It report.
**Reconnect** resumes delivery on the next 3DS poll; queued commands wait while
disconnected. This control does not change Windows firewall permission.
In PC-initiated mode, new commands require an active 3DS connection and any
pending commands are cancelled after the device has been absent for eight
seconds, so an old request cannot run in a later session.

The viewer can use an Xbox-style controller connected to the PC through
Chrome's Gamepad API. Enable it explicitly while the page is focused. The
left stick moves, the right stick looks, face and shoulder buttons map to
their 3DS counterparts, triggers map to ZL/ZR, and Menu/View map to
START/SELECT. The viewer sends only the newest short controller state; lost
browser focus or controller disconnect ends held input. Physical 3DS input
always takes priority. By default the viewer is bound to the PC's loopback
interface, so open it on that PC. The portable launcher also permits paired
devices on the same private Wi-Fi.

## Portable Windows folder and phone viewer

Build a standalone Windows folder from this source and your own game archive:

```powershell
tools\remote_assist\build_portable.ps1 -MorrowindBsa '.tools\goty-game-files\Data Files\Morrowind.bsa'
```

The resulting `build/remote-assist-portable/` includes one EXE, pairing and
viewer launchers, and a README. It needs no Python installation on the other
PC. The build extracts Morrowind's menu trim textures into the private package;
they remain outside Git. Copy the whole folder, including its `local/` folder
when carrying over a pairing. That folder contains the key, captures, and queue,
so keep the copy private. Alternatively, run Setup Pairing on the new PC and
copy its new `receiver.cfg` to the SD card. Both routes require the updated 3DS
build. The copied folder was smoke tested separately from the source tree.

Start Viewer uses `--viewer-lan`: it prints a private Wi-Fi URL and a six-digit
code. Open that URL on a phone or tablet on the same Wi-Fi and enter the code.
The browser gets a time-limited session cookie; five bad code attempts per
minute are blocked. The PC's private-network firewall must allow the viewer
port for other devices. Do not forward the port to the Internet. The PC's own
loopback viewer needs no code.

The device selector defaults to **New 3DS XL**, matching the current test
hardware and showing its C-stick and ZL/ZR. **Original 3DS** hides those
controls and suppresses right-stick and trigger input. The selection is saved
in this browser only; it does not change the running game or device firmware.
The simulated controls react to a detected Xbox controller even while the
3DS is disconnected. Separate LINK and PAD lights distinguish device
connectivity from local controller activity. Input reaches the 3DS only when
the session is armed, the device is connected, and Enable controller is on.

## QA commands from another PC terminal

The shared **Remote Pilot** viewer has Example, Morrowind and Halo presets
with the same panels. Unsupported and disconnected device actions are disabled.
Updated Morrowind builds provide device FPS, frame interval, work/CPU/GPU time
and memory readings over the paired reverse link. The viewer requests timing
at most once per second; it expires after five seconds. Timing is opt in on the
wire, so older MW-only receivers continue working without receiving new packet
types. The graph reports game timing separately from live preview delivery FPS.
Device timing is verified on the paired New 3DS. Full captures and existing
build logs transferred successfully while the preview remained connected.

The October 14 Balmora capture exposed missing near scenery: the fixed 12 MB
neighbour cutoff left six cells loaded with 11.3 MB still free. Admission now
uses the selected cell's decoded `.cel`/`.act` sizes with heap and linear
reserves. A blocked large cell does not prevent smaller neighbours from
loading; admitted neighbours remain in the complete 3x3 retention set.
Native loading of the actual Balmora data under a 9,009 KB linear-memory
snapshot loaded all nine cells with 5,523 KB left, including the southwest
terrain. Pressure, blocked-cell bypass, camera retention, idle, border and
Caldera return checks passed. The CIA compiled; device validation of this
streaming fix requires installing the new preview. Log captures now include
the current position, loaded-cell count and main/worker state before log tails.

```powershell
python tools/remote_assist/receiver.py console "unstuck"
python tools/remote_assist/receiver.py input A --frames 1
python tools/remote_assist/receiver.py input NONE --move-y 1 --frames 20
python tools/remote_assist/receiver.py shot
python tools/remote_assist/receiver.py status
```

Input is limited to 30 frames per request, allowed face/shoulder/menu buttons,
and four motion axes within -1..1. Home, power, and system controls are never
accepted. The updated PC-initiated mode checks for requests roughly every 20 ms while the
game is running; the original mode checks roughly every half second. Full
remote captures remain on the SD card in
`sdmc:/3ds/mw3ds/bug-it/` if transfer fails. `status` shows command output and
delivery state. A manual in-game **Bug It** press saves a report and screenshot
on the SD card and uploads both when the receiver is configured.

Use a trusted private LAN. The PC-initiated mode authenticates each request
without sending the pairing secret, but screen images and reports are not
encrypted in transit. Avoid public Wi-Fi, guest networks, VPN exposure, and
router port forwarding. The original mode sends its token on the LAN, so use
PC-initiated mode where that matters. Never paste `receiver.cfg`, the token,
a capture, or a report into a Git issue or commit. Running `setup` again cancels
outstanding requests; delete `tools/remote_assist/local/` to discard private
receiver state and generate a fresh token.
