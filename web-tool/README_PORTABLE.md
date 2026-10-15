# Remote Pilot portable bundle

Unzip `RemotePilot-portable.zip` anywhere on a PC with Python 3.11 or newer.
On Windows, run `run.cmd`; on macOS or Linux, run `sh run.sh`. Open
`http://127.0.0.1:38764/` in a browser. The launchers accept the same options
as `python receiver.py serve`, such as `--viewer-port 38766`.

The bundle contains the Morrowind and Halo3DS presets and the web viewer. It
contains no pairing tokens, device addresses, captures, reports, or theme
overrides. Those stay in the extracted folder's `local/` directory and are
created on that PC. To move an existing pairing to another PC, copy only the
needed private files from your old `local/` directory to the new one yourself;
keep them off shared drives and out of Git. The viewer starts without a LAN;
paired discovery resumes when a private network appears and follows later
network changes.

To create Morrowind pairing on the new PC, follow `README.md`'s **Pair a
Morrowind build** steps. For Halo3DS, follow **Pair a Halo3DS build**. Pairing
requires the matching device build and its SD config. The viewer can be used
without a connected device to inspect the presets and colors.

An Xbox controller is optional. Enable **remote controls**, then drag the
thumbsticks or the New model's C-stick, or hold the visible controller/device
buttons. Drag the top screen's left half to move and its right half to look.
Tap or drag the bottom screen for real touch inputs. Both
game presets share these controls; releasing or leaving the tab stops them.

The green **Example** preset appears first and runs only local previews. It
does not scan for, connect to, or send commands to a device. Morrowind and
Halo follow it in the dropdown. Touch needs the updated Morrowind CIA and
Halo v6 CIA. The mock device's centered badge stays generic **REMOTE PILOT**.
All three presets show the same panels, including the performance graph,
console, catalog and logs. Device actions are disabled when unavailable or
disconnected. Example displays local input previews and empty timing stubs.
Morrowind's updated timing CIA supplies real game FPS and work timing to the
same graph as Halo; older builds show that timing is unavailable.

**Grab full screens** also retrieves existing build logs for either preset.
Screens and available logs share a capture number, with download links in the
request history. Files and a manifest remain in `local/captures/`; missing logs
do not prevent screen capture. Morrowind needs the updated capture/log CIA.

`bundle-manifest.json` lists the SHA-256 and byte size of every included file.
The bundle is source-only and uses Python's standard library; it does not
include a Python interpreter or the owner's game data. Run
`python build_portable.py` from this folder to make the same bundle again.
