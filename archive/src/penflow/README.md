# penflow

penflow is a handwriting-to-typing pipeline for the reMarkable 2. It reads raw
pen events from the device's WACOM digitizer, streams them over TCP to a Windows
host, and either visualizes the strokes in real time or feeds them to the Windows
Ink vector handwriting recognizer, which types the recognized text into whatever
application has focus. The system exists because the reMarkable 2 has excellent
hardware — a low-latency EMR digitizer and a natural paper feel — but no native
way to export live pen input to a desktop. penflow bridges that gap without
modifying the device firmware.

---

## Architecture

```text
reMarkable 2 (ARM)                            Windows host
──────────────────                            ────────────

/dev/input/event1  (WACOM digitizer)
          │
          ▼
  penflow-server  (C, cross-compiled ARMv7)
    • poll() loop on digitizer fd + listen fd
    • stroke mode:  buffers BTN_TOUCH down→up, emits full stroke JSON
    • raw mode:     emits every settled ABS_X/Y/PRESSURE frame immediately
    • WACOM HW coords → display pixels (integer scaling)
    • single-client TCP slot, TCP_NODELAY
          │
          └─────────── TCP :2222 ──────────────────────────► StrokeClient
                                                              (penflow_client.py)
                                                                     │
                                              ┌──────────────────────┴──────────────────────┐
                                              ▼                                               ▼
                                     penflow_viz.py                                  penflow_ink.py
                                     pygame canvas                                   stroke buffer
                                     936×702 fixed window                            _commit_worker thread
                                     rotation / mirror UI                                    │
                                     0.25s raw→stroke grouping                               ▼
                                                                                  PowerShell subprocess
                                                                                  Windows Ink
                                                                                  InkRecognizerContainer
                                                                                  RecognizeAsync()
                                                                                             │
                                                                                             ▼
                                                                                  keyboard.write()
                                                                                  → focused application
```

---

## Quick start (end-to-end workflow)

### Quick start prerequisites

- reMarkable 2 connected via USB (host address `10.11.99.1`)
- SSH access to the device (`ssh root@10.11.99.1`)
- Both server binaries already deployed (see [Build](#build) below)
- Windows Python with `pip install pygame keyboard` (not WSL)

### Step 1 — Start the server on the device

```bash
ssh root@10.11.99.1
/opt/bin/penflow-server-raw
```

The server prints `penflow-server listening on port 2222` and blocks.
Use the raw-mode binary for both viz and ink; it gives finer-grained timing.

### Step 2 — Confirm orientation with the visualizer

Open a Windows terminal (not WSL):

```bash
cd src/penflow/host
python penflow_viz.py
```

Write a word on the tablet. The window should show it right-side up, matching
how you hold the device. The default is `rot=180`, `mirror_y=True`, which is
correct for landscape hold with the power button at bottom-left.

If the strokes appear mirrored or rotated:

- Use the `[0°]` / `[90°]` / `[180°]` / `[270°]` toolbar buttons or press `R`
  to cycle rotation.
- Use `[Mirror X]` / `[Mirror Y]` or press `X` / `Y` to toggle mirrors.
- Note the working values — you will need them in step 3.

### Step 3 — Match orientation in penflow_ink.py

Open `penflow_ink.py` and update the three constants at the top to match whatever
settings produced a correct image in the visualizer:

```python
ROTATION = 180
MIRROR_X = False
MIRROR_Y = True
```

### Step 4 — Run ink typing

Click into Notepad or any text application to give it focus.

In a separate Windows terminal:

```bash
cd src/penflow/host
python penflow_ink.py
```

Write on the tablet. After approximately 1.5 seconds of silence the word is
recognized and typed into the focused window. Write one word or a short phrase,
pause, then write the next word for best accuracy.

---

## penflow-server

### Source and binaries

| File | Purpose |
| --- | --- |
| `server/penflow-server.c` | Single source file for both modes |
| `server/_build/penflow-server` | Stroke-mode binary (deploy to RM2) |
| `server/_build/penflow-server-raw` | Raw-mode binary (deploy to RM2) |

Both binaries are compiled from the same source. Raw mode is selected at
compile time with `-DRAW_MODE`.

### Modes

#### Stroke mode (default binary)

The server buffers all `EV_ABS` frames that arrive between a `BTN_TOUCH` down
event and the corresponding `BTN_TOUCH` up event. Hover frames (pressure = 0)
are discarded. On pen lift it emits two newline-delimited JSON objects:

```json
{"type":"stroke","tool":"pen","pts":[[x,y,p],...]}
{"type":"lift","tool":"pen"}
```

`pts` is an array of `[x, y, pressure]` triples in display-pixel coordinates.
The stroke object is emitted atomically — the host receives the complete stroke
in one network write.

#### Raw mode (penflow-server-raw)

Compiled with `-DRAW_MODE`. Every settled `SYN_REPORT` frame that contains at
least one `ABS_X` or `ABS_Y` update is emitted immediately as a single-point
object:

```json
{"type":"raw","x":702,"y":934,"p":3800}
```

There is no buffering and no stroke boundary detection on the device side. The
host is responsible for grouping raw points into strokes using a silence-gap
heuristic. Raw mode is preferred for `penflow_ink.py` because it gives the host
full control over timing.

### Coordinate conversion

The WACOM digitizer reports coordinates in hardware units. The server converts
them to display pixel space before emitting JSON. The macros used are:

```c
#define WACOM_X_MAX  15725
#define WACOM_Y_MAX  20966
#define DISP_W       1404
#define DISP_H       1872

#define DISP_X(wx)  ((int)(wx) * DISP_W / WACOM_X_MAX)
#define DISP_Y(wy)  (DISP_H - ((int)(wy) * DISP_H / WACOM_Y_MAX))
```

`DISP_Y` inverts the Y axis because the WACOM hardware Y=0 is at the
USB-connector end of the device (bottom in portrait orientation), while display
Y=0 is at the top. After conversion, all coordinates are in portrait display
space with origin at top-left.

### Network

- Port: `2222` (TCP)
- Single-client slot: when a new connection arrives, the previous client is
  closed immediately.
- `TCP_NODELAY` is set on each accepted socket to minimize per-packet latency.
- `SIGPIPE` is ignored; write errors are detected via `MSG_NOSIGNAL` and cause
  the client slot to be released.
- `Ctrl+C` or `SIGTERM` shuts down cleanly (closes all fds, frees stroke buffer).

### Build

Run all build commands inside WSL.

#### Server build prerequisites

```bash
sudo apt install gcc-arm-linux-gnueabihf
```

#### Makefile targets

| Target | What it does |
| --- | --- |
| `make all` | Builds both `_build/penflow-server` and `_build/penflow-server-raw` |
| `make install` | `scp` stroke-mode binary to `root@10.11.99.1:/opt/bin/` |
| `make install-raw` | `scp` raw-mode binary to `root@10.11.99.1:/opt/bin/` |
| `make clean` | Removes `_build/` entirely |

The Makefile respects `CROSS_TC` (default `arm-linux-gnueabihf`) and `HOST`
(default `10.11.99.1`) as overridable variables:

```bash
make HOST=192.168.1.50 install
```

Full compiler flags used:

```text
-march=armv7-a -mfpu=neon -mfloat-abi=hard -O2 -Wall -Wextra -std=c99 -D_GNU_SOURCE
```

Both binaries are stripped after compilation.

#### Running the build

```bash
cd src/penflow/server
make all
make install-raw   # deploy raw-mode binary (recommended for ink)
make install       # deploy stroke-mode binary (optional)
```

### Running on the device

```bash
ssh root@10.11.99.1

# raw mode (recommended)
/opt/bin/penflow-server-raw

# stroke mode
/opt/bin/penflow-server
```

The server reads `/dev/input/event1` (the WACOM digitizer). If that path is
unavailable the process exits with an error. No daemon or init setup is included;
start it manually before running host scripts.

---

## penflow_client

`host/penflow_client.py` is the shared TCP receiver module. Both `penflow_viz.py`
and `penflow_ink.py` import it. It can also be run standalone as a debugging tool.

### StrokeClient class

```python
from penflow_client import StrokeClient

client = StrokeClient(host="10.11.99.1", port=2222)
```

#### Methods

| Method | Description |
| --- | --- |
| `connect()` | Opens TCP connection, sets `TCP_NODELAY`, wraps socket in text file. Raises `OSError` on failure. |
| `disconnect()` | Closes socket. Safe to call if not connected. |
| `events()` | Generator. Yields parsed dicts from the server until the connection closes. Raises `ConnectionError` on disconnect. Requires a prior `connect()` call. |
| `events_forever(on_connect=None, on_disconnect=None)` | Generator. Calls `connect()` internally, yields from `events()`, reconnects after any error with a 2-second delay. Calls optional callbacks on state changes. Never returns unless the caller breaks. |

#### Event types

Both server modes produce JSON that parses to one of these dict shapes:

**Stroke event** (stroke mode only):

```python
{"type": "stroke", "tool": "pen", "pts": [[x, y, p], ...]}
# x: 0-1403, y: 0-1871, p: 0-4095
```

**Lift event** (stroke mode only, follows every stroke event):

```python
{"type": "lift", "tool": "pen"}
```

**Raw event** (raw mode only):

```python
{"type": "raw", "x": 702, "y": 934, "p": 3800}
# x: 0-1403, y: 0-1871, p: 0-4095
```

All coordinates are in display-pixel space as described in [Coordinate
conversion](#coordinate-conversion) above.

### Usage as module

```python
from penflow_client import StrokeClient

client = StrokeClient("10.11.99.1", 2222)
for event in client.events_forever():
    if event["type"] == "stroke":
        pts = event["pts"]          # list of [x, y, pressure]
        print(f"{len(pts)} points")
    elif event["type"] == "raw":
        x, y, p = event["x"], event["y"], event["p"]
```

### Standalone usage

```bash
python penflow_client.py                   # default 10.11.99.1:2222
python penflow_client.py 192.168.1.50      # custom host
python penflow_client.py 10.11.99.1 2222   # host + port
```

Prints each received event as a formatted line. Useful for verifying data flow
before running viz or ink.

---

## penflow_viz

`host/penflow_viz.py` is the real-time stroke visualizer. Its primary purpose is
orientation verification: write something on the tablet and confirm the strokes
appear correctly oriented in the window before using `penflow_ink.py`.

### Viz install

```bash
pip install pygame
```

### Viz usage

```bash
python penflow_viz.py                  # default 10.11.99.1:2222
python penflow_viz.py 192.168.1.50     # custom host
python penflow_viz.py 10.11.99.1 2222  # host + port
```

### Window layout

The total window height is `CANVAS_H + TOOLBAR_H = 702 + 102 = 804 px`.
The width is always `936 px`. The window never resizes regardless of rotation.

```text
+--------------------------------------------------+
|                                                  |
|   canvas   936 x 702 px                          |
|   (strokes painted here, letterboxed)            |
|                                                  |
+--------------------------------------------------+  y=702
|  [0°]  [90°]  [180°]  [270°]   canvas 936x702... |  row 0  (34px)
+--------------------------------------------------+
|  [Mirror X  [X]]    [Mirror Y  [Y]]              |  row 1  (34px)
+--------------------------------------------------+
|  p-thresh: ----o----   [Clear [C]]  [Save [S]]   |  row 2  (34px)
+--------------------------------------------------+  y=804
```

The canvas area (`936 x 702`) is sized as 50% of the RM2 landscape dimensions
(`1872 x 1404`), giving a comfortable viewing size with no interpolation
artifacts at the default 1:2 pixel ratio.

### The transform() function

Strokes arrive from the server in RM2 display-pixel space (portrait, 1404 x 1872,
origin top-left). Before painting, each point is passed through `transform(x, y)`
which applies three steps:

**Step 1 — Rotation.** The rotation maps portrait display coordinates to a
rotated coordinate space `(rx, ry)` of size `rw x rh`:

| `_rotation` | `rx` | `ry` | `rw` | `rh` |
| --- | --- | --- | --- | --- |
| `0` | `x` | `y` | `RM_W` (1404) | `RM_H` (1872) |
| `90` | `RM_H-1-y` | `x` | `RM_H` (1872) | `RM_W` (1404) |
| `180` | `RM_W-1-x` | `RM_H-1-y` | `RM_W` (1404) | `RM_H` (1872) |
| `270` | `y` | `RM_W-1-x` | `RM_H` (1872) | `RM_W` (1404) |

**Step 2 — Mirror.** Applied within the rotated space:

- `mirror_x`: `rx = rw - 1 - rx`
- `mirror_y`: `ry = rh - 1 - ry`

**Step 3 — Letterbox scale.** Fits the rotated space `rw x rh` into the fixed
canvas `936 x 702` using the smaller of the two scale factors, then centres:

```python
scale = min(CANVAS_W / rw, CANVAS_H / rh)
ox = (CANVAS_W - rw * scale) / 2
oy = (CANVAS_H - rh * scale) / 2
return int(ox + rx * scale), int(oy + ry * scale)
```

This means all four rotations display without clipping and without the window
changing size.

### Rotation options

| Rotation | Visual effect |
| --- | --- |
| `0°` | Portrait, Y=0 at top. Device held upright, USB at bottom. |
| `90°` | Landscape. Power button at right side. |
| `180°` | Portrait upside-down. USB at top. |
| `270°` | Landscape. Power button at left side. |

Pressing `R` cycles through `0 → 90 → 180 → 270 → 0`.

### Mirror options

- **Mirror X**: flips strokes left-to-right within the rotated space. Use when
  horizontal writing direction appears reversed.
- **Mirror Y**: flips strokes top-to-bottom within the rotated space. Use when
  the top and bottom of the writing area are swapped.

Mirrors are independent of rotation and are applied after the rotation step.

### Default orientation

The defaults `rot=180`, `mirror_x=False`, `mirror_y=True` are correct for
**landscape hold with the power button at bottom-left**. In this position:

- The physical writing surface is landscape (wider than tall).
- The power button is at the bottom-left corner.
- The WACOM hardware X axis runs along the long dimension, Y along the short.
- After `rot=180` the display axes are both inverted, placing the physical
  top-right of the writing area at canvas top-left.
- `mirror_y=True` then re-inverts the Y axis so that writing at the physical
  top of the tablet appears at the top of the canvas.

This is the confirmed working configuration for this device and hold style.

### Pressure rendering

Strokes are painted as sequences of line segments between consecutive points.
Each segment uses the pressure value of its end point:

| Pressure | Line width | Color |
| --- | --- | --- |
| 0 (minimum) | 1 px | `rgb(200, 200, 200)` (light grey) |
| 4095 (maximum) | 6 px | `rgb(20, 20, 20)` (near black) |

Width: `max(1, round(1 + (p / 4095) * 5))`
Color value: `200 - (p / 4095) * 180`

### Raw mode support

When connected to `penflow-server-raw`, the server sends individual `raw` events
rather than complete strokes. `penflow_viz.py` handles this via two mechanisms:

1. **In the network thread**: when a new raw point arrives and the gap since the
   previous point exceeds `RAW_STROKE_GAP` (0.25 s), the accumulated `_cur_raw`
   list is moved to `_strokes` as a completed stroke.

2. **`_raw_flush_thread`**: a background thread that wakes every 50 ms and checks
   whether `_cur_raw` is non-empty and the last point was more than 0.25 s ago.
   This catches the final stroke after the pen lifts and no new events arrive.

The canvas appearance is identical regardless of which server binary is running.

### Keyboard shortcuts

| Key | Action |
| --- | --- |
| `R` | Cycle rotation: `0 → 90 → 180 → 270 → 0` |
| `X` | Toggle Mirror X |
| `Y` | Toggle Mirror Y |
| `C` | Clear canvas and stroke buffer |
| `S` | Save canvas as a timestamped PNG (`penflow_YYYYMMDD_HHMMSS.png`) |
| `Q` / `Esc` | Quit |

### Toolbar controls

| Control | Description |
| --- | --- |
| `[0°]` `[90°]` `[180°]` `[270°]` | Rotation radio buttons; active button highlighted blue. Clicking triggers a full canvas redraw. |
| `[Mirror X]` | Toggle; highlighted when active. Triggers full canvas redraw. |
| `[Mirror Y]` | Toggle; highlighted when active. Triggers full canvas redraw. |
| `p-thresh` slider | Pressure threshold `0–500`. Strokes whose maximum pressure is below this value are dropped and counted as `dropped`. Does not affect already-drawn strokes. |
| `[Clear]` | Clears canvas and discards all buffered strokes. |
| `[Save]` | Saves the current canvas surface to a PNG file. |

The status bar on the right side of toolbar row 2 shows connection state,
stroke count, and dropped count.

### Threading model

The application uses three threads:

| Thread | Role |
| --- | --- |
| Main thread (pygame) | Event loop, rendering at 60 fps |
| `net_thread` (daemon) | Runs `StrokeClient.events_forever()`, writes to `_strokes` / `_cur_raw` under `_lock` |
| `_raw_flush_thread` (daemon) | Checks for stale `_cur_raw` every 50 ms, flushes completed strokes |

Shared state (`_strokes`, `_cur_raw`, `_last_raw_t`, `_status`, `_stroke_count`,
`_dropped`) is protected by a single `threading.Lock`.

---

## penflow_ink

`host/penflow_ink.py` receives strokes, groups them into recognition batches,
submits them to the Windows Ink vector handwriting recognizer via a PowerShell
subprocess, and types the recognized text into the focused window.

### Ink install

```bash
pip install keyboard
```

Run under **Windows Python** (not WSL). The script calls `powershell.exe` to
access the Windows Ink WinRT API, which is not available in WSL.

### Ink usage

```bash
python penflow_ink.py                  # default 10.11.99.1:2222
python penflow_ink.py 192.168.1.50
python penflow_ink.py 10.11.99.1 2222
```

On startup the script prints its configuration:

```text
[ink] penflow ink  10.11.99.1:2222
[ink] rot=180  mirror_x=False  mirror_y=True
[ink] commit after 1.5s silence
[ink] using Windows Ink InkRecognizerContainer (vector, no OCR)
```

### Full pipeline

```text
raw / stroke events from StrokeClient
              │
              ▼
    _net_thread processes events:

    raw event:
      p < MIN_POINT_P (30)?  → discard (hover filter)
      gap since last point >= STROKE_GAP (0.25s)?
        yes → move _cur_stroke → _strokes_ready, start new _cur_stroke
      append point to _cur_stroke, update _last_pt_time

    stroke event (stroke-mode server):
      len(pts) >= 2?  → append directly to _strokes_ready, update _last_pt_time
              │
              ▼
    _commit_worker thread (polls every 50ms):
      _cur_stroke non-empty and gap >= STROKE_GAP?
        → flush to _strokes_ready
      _strokes_ready non-empty and silence >= COMMIT_PAUSE (1.5s)?
        → take snapshot of _strokes_ready, clear it
              │
              ▼
    recognize_strokes(strokes):
      for each stroke: apply _transform() → [x, y] float pairs
      serialize to JSON
      subprocess: powershell.exe -Command "& { <PS_SCRIPT> } -StrokesJson '...'"
              │
              ▼
    PowerShell script:
      loads Windows.UI.Input.Inking WinRT types
      builds InkStroke objects from point arrays
      adds strokes to InkStrokeContainer
      InkRecognizerContainer.RecognizeAsync(container, All)
      returns top text candidate per word, joined by spaces
              │
              ▼
    keyboard.write(text, delay=0.008)  → focused window
```

### Why Windows Ink instead of image OCR

An earlier version rendered strokes to a PNG and called `Windows.Media.Ocr`.
That approach was unreliable because OCR is designed for printed or scanned text,
not live handwriting. `InkRecognizerContainer` is the same recognition engine
used by the Windows handwriting input panel and Windows Journal. It operates
on **vector stroke geometry** — the exact sequence of pen positions — rather than
a rasterized image, giving substantially higher accuracy for both cursive and
printed handwriting.

Five English recognizers are available on this system:

- Microsoft English (US) Handwriting Recognizer
- Microsoft English (UK) Handwriting Recognizer
- Microsoft English (India) Handwriting Recognizer
- Microsoft English (Australia) Handwriting Recognizer
- Microsoft English (Canada) Handwriting Recognizer

`InkRecognizerContainer` selects the default recognizer automatically.

### The PowerShell script

The script is embedded as a string in `penflow_ink.py` and passed to
`powershell.exe -Command`. It:

1. Loads the `Windows.UI.Input.Inking` WinRT assembly via `ContentType=WindowsRuntime`.
2. Wraps `IAsyncOperation` in a helper function (`AW`) that calls `AsTask()` and
   `.Wait(-1)` to block synchronously — necessary because PowerShell has no native
   `await` for WinRT async operations.
3. Deserializes the `$StrokesJson` argument into an array of point arrays.
4. Builds an `InkStrokeContainer`, populates it with `InkStroke` objects
   constructed from `Windows.Foundation.Point` lists via `InkStrokeBuilder`.
5. Calls `RecognizeAsync` with target `All`, blocks on the result, extracts the
   first text candidate from each `InkRecognitionResult`, and joins them with
   spaces.
6. Writes the result string to stdout, which the Python subprocess captures.

The subprocess has a 20-second timeout. PowerShell stderr is printed to console
if the return code is non-zero.

### Tuning parameters

These constants are at the top of `penflow_ink.py`:

| Parameter | Default | Effect |
| --- | --- | --- |
| `ROTATION` | `180` | Rotation applied before sending to recognizer. Must match `penflow_viz.py`. |
| `MIRROR_X` | `False` | Horizontal flip. Must match `penflow_viz.py`. |
| `MIRROR_Y` | `True` | Vertical flip. Must match `penflow_viz.py`. |
| `COMMIT_PAUSE` | `1.5` | Seconds of silence after the last point before recognition fires. Increase if recognition fires before you finish a word; decrease for faster response. |
| `STROKE_GAP` | `0.25` | Seconds gap between raw points that marks a stroke boundary. Increase if single letters are being split across multiple strokes; decrease if two letters are being merged into one stroke. |
| `MIN_POINT_P` | `30` | Minimum pressure to accept a raw point. Filters out hover frames where the pen is near the surface but not touching. |

### Confirming orientation matches viz

Before using ink, run `penflow_viz.py` and write a test word. The strokes should
appear correctly oriented. Then ensure `ROTATION`, `MIRROR_X`, and `MIRROR_Y` in
`penflow_ink.py` are set to the same values. If they differ, the recognizer
receives strokes with a different geometry than what you see visually, and
recognition accuracy will be poor.

### Console output during recognition

```text
[ink] connected to 10.11.99.1:2222
[ink] recognizing  3 stroke(s)  412 pts ...
[ink] recognized: 'hello'
[ink] typed OK
```

If recognition returns nothing:

```text
[ink] no result — nothing typed
```

### Troubleshooting

| Problem | Solution |
| --- | --- |
| `keyboard.write()` raises `PermissionError` or similar | Run the terminal as Administrator. The `keyboard` library requires elevated privileges on Windows to inject keystrokes into other processes. |
| Recognition fires but returns empty string | Write larger letters, use more of the tablet height per letter, write more slowly. The recognizer needs enough geometric information per stroke to distinguish characters. |
| Recognition fires mid-word | Increase `COMMIT_PAUSE`. Default is 1.5 s; try 2.0–2.5 s. |
| Two words recognized together as one | Write a more deliberate pause between words (longer than `STROKE_GAP`). |
| Strokes look correct in viz but recognition is wrong | Verify that `ROTATION`/`MIRROR_X`/`MIRROR_Y` in `penflow_ink.py` exactly match the viz settings. |
| `powershell.exe` not found | The script tries `C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe` first, then falls back to `powershell.exe` on PATH. Ensure Windows PowerShell (not PowerShell Core) is installed. |
| Script starts but never recognizes anything | Confirm `penflow-server-raw` is running on the device and the device is reachable at `10.11.99.1`. Check `[ink] connected` appears in console output. |

---

## Coordinate system

### Spaces

| Space | Width | Height | X origin | Y origin | Notes |
| --- | --- | --- | --- | --- | --- |
| WACOM hardware | 15725 | 20966 | USB-connector end | USB-connector end (Y increases away from USB) | Raw digitizer units |
| Display pixels (server output) | 1404 | 1872 | Top-left (portrait) | Top-left (portrait) | Server converts and Y-inverts |
| Host canvas (viz, ink) | varies | varies | Depends on rotation | Depends on rotation | transform() applied to display-pixel coords |

### Conversion formulas

**WACOM hardware → display pixels** (applied inside `penflow-server.c`):

```text
display_x = wacom_x * 1404 / 15725
display_y = 1872 - (wacom_y * 1872 / 20966)
```

**Display pixels → host canvas** (applied in `transform()` in viz and ink):

1. Apply rotation (see rotation table in [penflow_viz — The transform() function](#the-transform-function))
2. Apply mirror (optional)
3. Scale with letterbox fit (viz only; ink skips this step as no rendering is needed)

---

## Device orientation reference

The table below shows what the writing surface looks like for each rotation and
mirror combination. "Top" means the physical edge that appears at the top of the
canvas.

| `rot` | `mirror_y` | `mirror_x` | Physical orientation | Top edge | Power button |
| --- | --- | --- | --- | --- | --- |
| `0` | `False` | `False` | Portrait | USB end at bottom | Right side (mid) |
| `0` | `True` | `False` | Portrait (Y flipped) | USB end at top | Right side (mid) |
| `90` | `False` | `False` | Landscape | Short edge | Right end |
| `90` | `True` | `False` | Landscape (Y flipped) | Short edge | Left end |
| `180` | `False` | `False` | Portrait upside-down | USB end at top | Left side (mid) |
| `180` | `True` | `False` | Landscape (effectively) | — | Bottom-left |
| `270` | `False` | `False` | Landscape | Short edge | Left end |
| `270` | `True` | `False` | Landscape (Y flipped) | Short edge | Right end |

**Confirmed working configuration for this device:**

```text
rot=180, mirror_x=False, mirror_y=True
Device held landscape, power button at bottom-left corner.
```

In this configuration the tablet's long axis is horizontal. Writing left-to-right
on the physical surface produces left-to-right strokes on the canvas. The top of
the physical writing area maps to the top of the canvas.

---

## Archive

`src/penflow/archive/` contains prototype servers written during the development
of the pipeline. They are kept for reference but are fully superseded by
`penflow-server.c`. None of the archive files are built by the current Makefile.

| File | Notes |
| --- | --- |
| `rmServeWacomInput.c` | Original prototype: streams raw `input_event` structs (not JSON) over TCP |
| `optimized-stylus-server.c` | Stylus-only server, port 33333 |
| `optimized-touch-server.c` | Touch-only server, port 33334 |
| `combined-input-server.c` | Both stylus and touch, pthreads, dual ports |
| `rm-input-handler.c` | Event parsing and stroke reconstruction utilities (library-style) |
| `lamp-server.c` | Pre-rename version of penflow-server (from when the project was called "lamp") |

---

## Requirements

### Server build dependencies (WSL)

| Package | Purpose |
| --- | --- |
| `gcc-arm-linux-gnueabihf` | ARM cross-compiler toolchain |
| `make` | Build system |
| SSH client + `scp` | Deploying binaries to the device |

Install: `sudo apt install gcc-arm-linux-gnueabihf make`

### Windows host dependencies (Python)

| Package | Used by | Install |
| --- | --- | --- |
| `pygame` | `penflow_viz.py` | `pip install pygame` |
| `keyboard` | `penflow_ink.py` | `pip install keyboard` |
| `socket`, `json`, `threading`, `subprocess` | all host scripts | Python standard library |

Python version: 3.8 or later. Must be Windows CPython (not WSL) when running
`penflow_ink.py`, because `powershell.exe` and the `keyboard` library both require
a native Windows process.
