# Adapter API and preset contract

The viewer is game neutral. Presets supply the name, artwork, colors, and
capability flags. Device transports own wire protocol, pairing, and capture
conversion. A third party should be able to add a game without putting its
name, console brand, or art in the shared viewer files.

## Preset manifest

Each `presets/<id>/manifest.json` contains:

| Field | Use |
| --- | --- |
| `id`, `name`, `order`, `mark` | Stable selector ID, visible name, order, short badge. |
| `transport` | Transport implementation key. The legacy receiver uses `legacy-reverse-v1`; adapter presets use `python-v1`. |
| `models` | Supported shell choices: `original`, `new-xl`. |
| `capabilities` | Viewer modules such as `screenshot`, `stream`, `audio`, `controller`, `console`, `input`, `report`, `log`, `perf`, `catalog`, `preview`. |
| `theme` | Nine six-digit hex colors: `background`, `surface`, `surface2`, `line`, `text`, `muted`, `accent`, `accent2`, `glow`. |
| `style`, `styleSheet` | Optional preset-only visual rules. The current heritage preset uses a local stylesheet and private trim images. |
| `analogInput`, `inputButtons`, `controllerOriginalFull`, `remoteReport`, `remoteLog` | Optional manual control, controller model mapping, and request availability. |

The receiver validates IDs and theme values before exposing manifests. A
stylesheet must remain inside its preset directory and never load external
URLs. Game names belong in manifests, catalogs, tests, and transport adapters.
The shared `viewer.html`, `viewer.js`, `viewer.css`, and `themes.css` should
remain independent of a particular game or device brand.

An optional `catalog.json` can describe maps, modes, and preview classes. It
contains metadata only; a preset with `preview` can ask the game to display
one of its installed assets and return a fresh screen capture. Owner assets
stay on the device.

## Add a local transport without editing the viewer

Set `transport` to `python-v1` and place an `adapter.py` beside the preset's
`manifest.json`. The receiver loads only that exact file from a validated
preset directory. The adapter is executable Python, so install only code you
trust. It may import sibling helper modules with relative imports. Its factory
receives a private `local/<preset-id>/` folder and the validated manifest:

```python
def create_adapter(local_dir, manifest):
    return MyAdapter(local_dir, manifest)

class MyAdapter:
    def status(self):
        # Called by a one-second background poll, never by an HTTP worker.
        return {
            "connected": False, "session": False, "host": "",
            "discovery": "waiting for paired device", "meta": None, "perf": None,
        }

    def request(self, kind, payload):
        # A bounded worker calls this after the receiver checks the selected
        # preset, live session, link switch, and capability flag.
        raise NotImplementedError
```

`start()` and `stop()` are optional lifecycle methods. `set_network_host(host)`
and `set_active(callback)` can optionally receive the PC LAN address and a
callback indicating whether the preset is selected. `status()` must report
cached state promptly. `connected` and `session` are booleans; `host` and
`discovery` are short strings; `meta` and `perf` are optional JSON objects.
The viewer keeps shared panels visible across presets and disables unsupported
device actions. `perf` uses finite nonnegative `fps`, `frameMs`, `workMs` and
an advancing `timestampMs`; device timing is separate from preview delivery FPS.
The combined metadata and performance JSON may not exceed 8 KB. Keep pairing
tokens and other secrets out of these fields. A failing adapter is shown as
disconnected and leaves the viewer running.

`request(kind, payload)` supports `console`, `input`, `gamepad`, `shot`, `stream`,
`report`, `log`, `perf`, and optional `preview`. Console payloads are printable commands up to
127 characters; input uses `<hex button mask> <frames> <moveX> <moveY>
<lookX> <lookY>`. Other requests use `-`. Return a text result of at most
4 KB for console, input, and perf. Return UTF-8 text of at most 64 KB for
report and log; the receiver saves it privately and records the filename.
For `shot` and `preview` return an uncompressed 400×480 24-bit BMP. For `stream`, return
an uncompressed 200×240 24-bit BMP, with the top screen above the lower. An
adapter with the `audio` capability may return `(bmp, pcm)` for `stream`, where
`pcm` is at most 16 KB of mono signed 16-bit little-endian audio sampled at
16,364 Hz. Audio is optional on each frame and is not stored with captures.
The receiver validates these images and saves full captures outside Git.
`preview` receives a selection such as `map:bloodgulch` or
`weapon:pistol:bloodgulch`. The adapter must validate it against its own
catalog and refuse unavailable device states; it should display the selected
asset before capturing. A selection must never start gameplay implicitly.
For `gamepad`, the receiver sends a complete standard controller snapshot in
the form `buttons=0001,lx=250,ly=-500,rx=0,ry=0,lt=0,rt=700,frames=8`.
The button mask uses browser Gamepad API bits 0 through 15; stick values are
signed thousandths and triggers range from 0 to 1000. New snapshots replace
older pending ones. The receiver drops stale snapshots before dispatch, and
the device adapter must release remote input after a short timeout, even if
the browser closes or the network breaks. The receiver does not retry a
timed-out gameplay action. Adapters own device authentication, address
discovery, transport framing, timeouts, and safe short input holds.
`python-v1` supports controller input only when its manifest declares
`controller`, and live audio only when it declares `audio`.

## Local HTTP viewer API

All JSON-changing calls use `POST` with `Content-Type: application/json` and
`X-Remote-Pilot-Viewer: 1`. The viewer is bound to `127.0.0.1` by default;
LAN mode uses a short pairing code and a secure cookie.

| Endpoint | Request or result |
| --- | --- |
| `GET /api/state` | Selected preset, connection/session state, queue, capture versions, optional device metadata and performance. |
| `GET /api/presets` | Ordered validated manifests and selected ID. |
| `POST /api/preset` | `{ "id": "preset-id" }`; persists local selection. |
| `POST /api/theme` | `{ "id": "preset-id", "colors": { "accent": "#3388cc" } }`; an empty object resets overrides. |
| `GET /api/catalog` | Selected preset's optional metadata. |
| `POST /api/link` | `{ "connected": true | false }`; PC-side command gate. |
| `POST /api/shot`, `POST /api/stream` | Request full capture or disposable preview. |
| `POST /api/capture` | Shared screen + optional existing-log bundle for any preset; returns `{capture, id, tasks}`. Reuses a pending bundle. |
| `GET /captures/<filename>` | Download a saved BMP, log TXT or capture JSON manifest through the authenticated viewer. |
| `POST /api/preview` | With a capable preset, `{ "kind": "map", "id": "bloodgulch" }` or `{ "kind": "weapon", "id": "pistol", "map": "bloodgulch" }`; opens the game's installed 3D preview and saves a full capture. |
| `POST /api/console`, `POST /api/input`, `POST /api/gamepad` | Bounded control requests; availability is transport dependent. |
| `POST /api/touch` | `{x: 0..319, y: 0..239, down: boolean}`; coalesced real bottom-LCD touch, shared by both game adapters. |
| `POST /api/report`, `POST /api/log`, `POST /api/perf` | Optional device diagnostics. |
| `GET /latest.bmp`, `GET /live.bmp` | Stacked top and bottom screen captures. |

Capture and report bodies are limited before parsing, written to ignored
`local/captures/`, and never included in `/api/state`. Display only from the
active preset so changing games cannot reveal the prior game's screen as a
current one.

`capture_api.py` atomically reserves screenshot and optional diagnostic tasks,
associates received files by task ID, and writes `capture-N.json`. `/api/state`
includes the selected preset's bundle IDs, task status and artifact filenames,
never file bodies. Presets advertise `remoteLog` / `remoteReport`; absent or
empty log results leave a successful screenshot with no invented log file.
Plugin collection is sequential. Legacy Morrowind queues a bounded `report`
action for its existing log tails, with a result acknowledgement followed by
the report file. File actions remain sent until their artifact arrives.

`touch_api.py` validates the shared LCD coordinates and encodes
`x=123,y=90,down=1`. Plugin request kind is `touch`; both device protocols use
that same payload. A release uses down=0. Refresh held samples at up to 10 Hz;
devices expire them at 900 ms and preserve physical-input priority. The Example
preset blocks all device actions and skips device discovery.

## Device transport responsibilities

An adapter must implement authentication with a private pairing token,
bounded request and response lengths, a heartbeat, connection metadata,
screen capture, and safe failure behavior. It should make each request
idempotent or identify it with a request ID; a timeout must not silently
retry a gameplay action. Input should have a short finite hold time and
leave physical controls usable. Captures should be converted to a stacked
24-bit BMP with the top screen above the lower one; the viewer currently
expects 400×480 for a full capture and 200×240 for preview.

The RP1 client interface in `halo_adapter.py` is a concrete example:

```python
adapter = HaloAdapter(device_ipv4, port, token_hex)
adapter.heartbeat()
metadata = adapter.meta()
sample = adapter.perf()
image = adapter.shot_bmp()
preview = adapter.stream_bmp()
result = adapter.input(keys=0x10, frames=4)
```

The legacy transport uses its own challenge, session, input axes, optional
audio preview, and Bug It upload route. Its protocol is intentionally kept
separate from RP1. New device protocols should use a new transport key and
adapter module; they should not inherit either game's wire identity or token.
Updated Morrowind builds send `MW3DS1 perf 0 <bytes>` followed by at most
1,024 bytes of JSON: `fps`, `frameMs`, `workMs`, `cpuMs`, `gpuMs`,
`linearFreeKb`, `heapUsedKb`, `timestampMs`. This is an authenticated,
persistent-socket response and writes no capture file. The shared state route
exposes the latest valid sample only while contact and timing are fresh.
The viewer requests legacy telemetry through coalesced `POST /api/perf`
at at most 1 Hz. Its authenticated `0 perf -` action opts the device in for
five seconds. Older receivers never request it, so their wire behavior remains
compatible; older devices ignore the optional action and keep their link alive.

The legacy device wire protocol and the RP1 preset retain separate
implementations. Additional transports register through `python-v1` without
modifying the shared viewer or receiver routing. An adapter may provide
`configure(device_host, port)` for the generic `setup-preset <id>` command;
its documentation should state where to copy the returned private SD file.
