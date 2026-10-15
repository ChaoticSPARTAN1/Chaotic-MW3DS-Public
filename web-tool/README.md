# Chaotic RemotePilot by Kevin Boggs

# Remote Pilot

Remote Pilot is a local PC viewer for paired handheld game builds. It shows both
screens, queues bounded QA actions, keeps captures and reports in a private
folder, and selects a game preset from the header. The disconnected shell is
green; a connected device uses its preset colors. No game files, pairing
tokens, or captures belong in this repository.

This source snapshot is included under the parent repository GPLv3 license.
Personal pairing, network settings, captures and theme overrides stay in the
local-only `local/` directory and are never part of this snapshot.

For a clean copy on another PC, run `python build_portable.py`. The resulting
`dist/RemotePilot-portable.zip` includes both presets, the viewer, launchers,
and a file checksum manifest. Unzip it and follow [README_PORTABLE.md](README_PORTABLE.md).
The archive excludes `local/`, including pairing keys and captures.

## Run the viewer

Python 3.11 or newer is sufficient for the receiver; it uses the standard
library. From this directory:

```text
python receiver.py serve
```

Open `http://127.0.0.1:38764/`. When reverse pairing is configured, the
receiver uses the current PC's private LAN address, searches its /24 for the
paired device, and caches the device's last address. A stale PC address in a
copied SD pairing file does not steer discovery to the old network. If the PC
has more than one private network adapter, pass `--pc-host <current LAN IPv4>`.
The local viewer starts even before a private LAN is available. The receiver
resumes paired discovery when the LAN appears and updates game adapters if the
PC changes networks while it is running.
An explicitly configured device address can be used with
`--reverse-host <device IPv4>`. Add
`--viewer-lan` only when a phone or tablet on the same private network needs
the viewer; that mode requires a one-session pairing code. The viewer's
**Disconnect** control pauses remote commands locally. Device-side remote
access also needs an armed session. For Halo, Disconnect stops authenticated
polling. Its top-screen badge changes from LIVE to LINK within eight seconds;
in-game Bug It requests can transfer again after reconnecting.

With the viewer running, `python receiver.py console getpos`,
`python receiver.py input A --frames 1`, and `python receiver.py shot` send
commands through that process. Use `--viewer-port` with a nondefault viewer
port. `python receiver.py status` reads the local request history.

Select a preset with the header menu. Available controls and theme update
with it; the centered device badge stays **REMOTE PILOT**. **Colors** changes four palette
colors for the selected preset; **Restore preset colors** clears local
overrides. Theme changes live only in ignored `local/themes.json`.

## Mouse and controller controls

Enable **remote controls** in the controller bridge. An Xbox controller is
optional: drag the MOVE and LOOK thumbsticks, the device's circle pad or the
New model's C-stick nub. Hold the controller or device preview's buttons with
the mouse. Keyboard Space or Enter also presses a focused preview button.
Drag the left half of the top screen to move; drag its right half to look.
Tap or drag the bottom screen to use actual game touch inputs.
These controls use the same gamepad bridge for both Morrowind and Halo3DS.
For a simultaneous press, hold Ctrl while clicking multiple device or quick
control buttons, then release Ctrl. An ordinary click still sends one button.

Release stops the selected control. Switching games or device models, losing
tab focus, disabling controls or disconnecting clears the held mouse input.
An idle enabled mouse sends no repeated input, leaving the link available for
live video. Mouse buttons can be used alongside a connected controller;
dragging a stick overrides that controller's matching stick until release.

On October 14, 2026, the physical New 3DS reconnected after the PC restart.
Morrowind returned live screen frames and non-silent audio samples. Browser
tests verified mouse MOVE, LOOK, both axes of the device C-stick, screen
dragging, START pause/resume, full captures and read-only console results.
A full capture briefly interrupted the link and cancelled one queued console
query; discovery recovered and a fresh query completed. A newer local Morrowind
CIA moves SD screenshot writes to a worker and sends the full file across
render frames; host tests pass, but its physical capture test is pending.
Halo's shared input transport has
host tests; physical Halo controller and streaming validation remains pending.

On October 15, the physical Morrowind session paired again and completed a
fresh full-screen capture, a 20,720-byte runtime report, and a read-only
`getcell` query. A subsequent live frame and 11,840 bytes of non-silent PCM
arrived while the connection remained paired; that frame's reported transfer
time was 144 ms. No movement, position, or gameplay input was sent in this
check. Private evidence is under `local/captures/physical-link-20261015-*` and
capture 10. This confirms the installed build's live connection; it does not
confirm installation of the newer locally prepared MW3DS update.

## Capture screens with build logs

The dropdown lists **Example**, **Morrowind**, then **Halo**. Example is the
green local preview: it has no device connection, scan, remote actions or game
captures. A fresh portable folder starts in Example; saved game selection persists.

All presets show the shared connection, capture/audio, performance, controller,
quick controls/console, catalog, and request-log panels. Unsupported actions and
actions awaiting a device are disabled with an explanation. Example keeps mouse,
controller and touch visualization local; its graph has no device timing samples.
Both game presets use the same graph for device frame interval and work time.
The updated Morrowind timing build sends one bounded sample per second over the
paired reverse link; samples expire after five seconds. Older builds keep working
and show a telemetry-unavailable message. Preview delivery FPS remains separate
from game FPS. Morrowind timing and connection smoothness need physical validation.

The bottom device screen accepts real 320x240 LCD taps and drags using the
shared `/api/touch` route. The top screen and thumbsticks provide movement
and look controls. Touch samples are coalesced at up to 10 Hz, released when
the pointer lifts or the tab loses focus, and expire on the device after
900 ms without refresh. Physical device input takes priority. Morrowind needs
the new touch CIA; Halo needs the v6 touch CIA. Physical touch QA is pending.

**Grab full screens** uses the shared `POST /api/capture` API for either game.
It collects the screens plus existing build logs when the build provides them.
Morrowind packages the last 16 KiB of its runtime log and up to 4 KiB each of
crash and watchdog logs. Halo retrieves its existing engine log tail.
Missing logs are reported as unavailable; the screen capture can still succeed.
The updated Morrowind CIA is required for remote log retrieval.

Screens, log files and a `capture-N.json` manifest are saved under the private
`local/captures/` directory. Each request row shows its capture number and a
download link when its artifact arrives. Repeated clicks or automatic capture
reuse a pending bundle. Legacy `/api/shot` remains a screenshot-only request.

## Pair a Morrowind build

```text
python receiver.py setup --host <this PC's private IPv4 address> --session --reverse
```

Copy the generated `local/receiver.cfg` to
`sdmc:/3ds/mw3ds/bug-it/receiver.cfg` on the device's SD card. Start the
compatible game build, open its Bug It / PC Link screen, and enable the link.
The PC can then use `serve --reverse-host auto`. The original receiver can
still accept manual Bug It reports when the game uses its older device-to-PC
transfer mode.

## Pair a Halo3DS build

```text
python receiver.py setup-preset halo --device-host auto
```

Copy the generated `local/halo-device.cfg` to
`sdmc:/halo-source/remote-pilot.cfg` before booting the matching device build.
The user's `session=on` setting remains active across boots for automatic
reconnection. Set `session=off` in that SD file and restart the game to turn
the listener off. The same token stays in ignored local files when
`setup-preset halo` is rerun. The Halo3DS adapter supports authenticated
screens, opt-in live preview and audio, digital buttons, console expressions,
Bug It screenshot/report transfer, and frame timing. The map catalog names
ten campaign and nineteen multiplayer maps and identifies PC and original
console availability; it does not claim that any map is installed. A captured
3D preview shows the device's current in-game selection, using the owner's
installed map data.

The Halo catalog can open an owner-installed PC multiplayer map or weapon and
vehicle class in the game's 3D menu, then capture its actual preview. This
requires the game to be at its main menu. Campaign entries remain descriptive.

The Halo preset now accepts browser Xbox-style controller snapshots through a
bounded, coalesced bridge, including both sticks and triggers. The matching
device `pad` action is built and host-tested. A local emulator session has
connected through the viewer API and returned full captures, metadata, and
performance readings. Physical hardware has not yet been paired, so controller
feel and performance remain unverified on either device model. The matching
build and SD config must be installed before the Halo preset can connect to
the physical device.

With an armed Halo build, the viewer searches automatically. If its link is
enabled but no device responds, **Retry connection** starts a fresh private-LAN
scan; it cannot arm an off session or launch the game. The optional Halo dev
build adds **SELECT+X** from the main or pause menu for **Bug It / PC Link**.
That panel shows whether the listener is armed, waiting, recently authenticated,
or in error; **A** retries the local listener. Normal builds omit this panel.

## Files and privacy

- `presets/*/manifest.json` declares names, colors, device models, and
  capabilities. `presets/*/catalog.json` is optional descriptive content.
- A trusted local preset can register `transport: python-v1` with its own
  `presets/<id>/adapter.py`. The receiver loads that module at startup; see
  [ADAPTER_API.md](ADAPTER_API.md) for the bounded status and request contract.
- `local/` holds tokens, SD configs, captures, reports, theme overrides, the
  queue, and cached device addresses. It is ignored by Git.
- `receiver.py` serves the viewer on localhost by default and requires the
  viewer header for state-changing API calls. The optional LAN viewer uses a
  pairing cookie, origin checks, and private-address restrictions.
- Transport requests use fresh HMAC challenges and bounded payloads. The
  active game decides whether to arm remote access; screen and input calls
  cannot turn on a disabled device session.

See [ADAPTER_API.md](ADAPTER_API.md) for the preset format, HTTP endpoints,
device transport contracts, and how to add another game.

### Performance capture

The Performance capture checkbox is available in every preset and both device layouts. It defaults to off and remembers the choice per preset. Turning it off stops automatic timing requests and clears the graph; connection checks, Bug It, screenshots, and live preview remain available. A timing request already in flight may finish.
