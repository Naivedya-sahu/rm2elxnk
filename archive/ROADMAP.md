# rm2elxnk — Project Roadmap

> reMarkable 2 input layer toolkit: inject synthetic events (lamp), capture
> gestures (genie), run interactive shape tools (iago), and stream live
> handwriting to a Windows host for real-time visualization and text typing (penflow).

---

## Subsystems at a glance

| Component      | Location            | Language   | Status           |
| -------------- | ------------------- | ---------- | ---------------- |
| lamp           | src/lamp/           | C++ (.cpy) | Done             |
| genie          | src/genie/          | C++ (.cpy) | Done             |
| iago           | src/iago/           | C++ (.cpy) | Done             |
| penflow-server | src/penflow/server/ | C (ARM)    | Done             |
| penflow-client | src/penflow/host/   | Python     | Done             |
| penflow-viz    | src/penflow/host/   | Python     | Done             |
| penflow-ink    | src/penflow/host/   | Python     | Done (testing)   |

---

## lamp — synthetic input injector

Reads commands from stdin and injects synthetic pen/touch events into
`/dev/input/eventN` using Linux `input_event` structs.

- [x] Opens `/dev/input/event0-2`, identifies WACOM and multitouch fds by capability probing
- [x] Full pen command set: `down`, `move`, `up`, `line`, `rectangle`, `circle`, `arc`, `roundedrectangle`, `bezier`
- [x] `fastpen` / `fasterase` variants (2ms inter-event sleep vs 10ms)
- [x] Eraser commands: `down`, `move`, `up`, `line`, `circle`, `rectangle`
- [x] Finger/touch commands: `down`, `move`, `up`
- [x] Swipe gestures: `left`, `right`, `up`, `down` (two-finger multitouch)
- [x] Sleep commands: `sleep on/off`, `sleep N`
- [x] `LAMP_MOVE_PTS` env var controls interpolation point count
- [x] Text rendering pipeline (three isolated stages):
  - [x] `text/1_ttf_to_json.py` — TTF/OTF → `glyphs.json` (De Casteljau flattening, 21-unit cap height)
  - [x] `text/2_json_to_header.py` — `glyphs.json` → `font_strokes.h` (compiled into binary)
  - [x] `text/3_preview.py` — preview text output without device
- [x] `pen text ox oy size text...` on-device command
- [x] Coordinate mapping macros (`PEN_X/Y`, `TOUCH_X/Y`)
- [x] Full README.md

**No open items.**

---

## genie — gesture recognizer daemon

Runs on RM2, classifies touch gestures, and executes configured actions.

- [x] Reads touch events from `/dev/input/eventN` via rmkit input layer
- [x] `gesture_parser.cpy`: classifies swipes, taps, palm events from raw touch data
- [x] Configurable via `genie.conf`; runs as systemd service (`genie.service`)
- [x] Example config covers common gesture-to-action mappings

**No open items.**

---

## iago — interactive shape placer

Runs on RM2; lets the user drag shape handles on-screen, then outputs
lamp commands to stdout.

- [x] Shapes: line, h.line, v.line, rect, circle, bezier, table
- [x] Pressing OK outputs lamp commands
- [x] `Shape::to_lamp()` virtual method pattern

**No open items.**

---

## penflow — handwriting streaming pipeline

All penflow components live under `src/penflow/`. See `src/penflow/README.md`
for full documentation.

### penflow-server (ARM C binary)

- [x] Reads `/dev/input/event1` (WACOM digitizer) non-blocking via `poll()`
- [x] Converts WACOM hardware coords to display pixels:
  - `DISP_X(wx) = wx * 1404 / 15725`
  - `DISP_Y(wy) = 1872 - (wy * 1872 / 20966)`
- [x] Stroke mode: groups `ABS_X/Y/PRESSURE` events between `BTN_TOUCH` down/up, skips hover (p=0), emits JSON on lift
- [x] Raw mode (`-DRAW_MODE`): emits every `SYN_REPORT` immediately as `{"type":"raw",...}`
- [x] Single-client TCP slot on port 2222, `TCP_NODELAY`, non-blocking server socket
- [x] Makefile: `make all`, `make install`, `make install-raw` (cross-compile in WSL, deploy via scp)
- [x] Deployed to `/opt/bin/penflow-server` and `/opt/bin/penflow-server-raw`

### penflow-client (Python module)

- [x] `StrokeClient` class: `connect()`, `events()`, `events_forever()` with auto-reconnect (2s delay)
- [x] Handles `stroke`, `lift`, and `raw` event types
- [x] Used as shared module by viz and ink scripts

### penflow-viz (Python, pygame)

Real-time stroke visualizer on Windows. Used to verify orientation before
enabling ink typing.

- [x] Fixed `936 x 804px` window — never resizes on rotation change
- [x] Letterbox scaling: `scale = min(CANVAS_W/rw, CANVAS_H/rh)` with centred offsets
- [x] Rotation radio buttons: `[0]` `[90]` `[180]` `[270]`
- [x] Mirror toggles: `[Mirror X]` `[Mirror Y]`
- [x] Pressure threshold slider, `[Clear]`, `[Save]` (timestamped PNG)
- [x] Pressure-based line width (1-6px) and color (grey to black)
- [x] Raw-mode support: 0.25s gap detector reconstructs strokes from raw points
- [x] Default confirmed orientation: `rot=180, mirror_y=True` (landscape hold, power button bottom-left)
- [x] Keyboard shortcuts: `R` cycle rotation, `X`/`Y` mirrors, `C` clear, `S` save, `Q` quit

### penflow-ink (Python, Windows Ink) — awaiting live test

Receives strokes, recognizes handwriting via Windows Ink native vector
recognizer, and types the result into the focused window.

- [x] Works with raw-mode server (preferred) and stroke-mode server
- [x] Raw to stroke grouping by 0.25s gap detection
- [x] Commits batch after 1.5s silence
- [x] Sends strokes as `InkStroke` objects to `InkRecognizerContainer.RecognizeAsync()` via PowerShell
- [x] No image rendering, no OCR — pure vector recognition (same engine as Windows handwriting panel)
- [x] 5 English recognizers available on device
- [x] Types result via `keyboard.write()` (Unicode-safe)
- [x] PowerShell path hardcoded with PATH fallback
- [ ] **Live handwriting test not yet confirmed** — needs end-to-end run with real strokes

---

## Open items

| # | Item                                                                          | Priority |
| - | ----------------------------------------------------------------------------- | -------- |
| 1 | Run `penflow_ink.py` end-to-end with real handwriting                         | High     |
| 2 | Deploy `penflow-server-raw` to device (`make install-raw`) if not done        | High     |
| 3 | Tune `COMMIT_PAUSE` / `STROKE_GAP` for natural writing rhythm                 | Medium   |
| 4 | `keyboard.write()` requires admin on some Windows setups — add fallback       | Medium   |
| 5 | Consider systemd unit for penflow-server (auto-start on RM2 boot)             | Low      |
| 6 | penflow-server stdin pass-through (backwards compat with lamp piping)         | Low      |

---

## Architecture overview

```text
reMarkable 2 (ARM)                          Windows host
──────────────────                          ────────────

/dev/input/event1   (WACOM digitizer)
        |
        v
penflow-server  (C, ARM cross-compiled)
  stroke mode: group BTN_TOUCH -> JSON stroke
  raw mode:    every SYN_REPORT -> JSON point
        |
        +------------ TCP :2222 ----------------------> StrokeClient
                                                               |
                                           +-------------------+-------------------+
                                           v                                       v
                                    penflow_viz.py                       penflow_ink.py
                                    pygame canvas                   InkRecognizerContainer
                                    orientation/debug                    |
                                                                   keyboard.write()
                                                                         |
                                                                   focused window
```

---

## Coordinate spaces

| Space        | X range | Y range | Notes                         |
| ------------ | ------- | ------- | ----------------------------- |
| WACOM HW     | 0-15725 | 0-20966 | Y=0 at top, X=0 at USB end    |
| Display (px) | 0-1403  | 0-1871  | top-left origin, portrait     |
| Multitouch   | 0-767   | 0-1023  | Y inverted vs display         |

### lamp direction (display to hardware)

```c
PEN_X(x)   = x * 15725 / 1404
PEN_Y(y)   = (1872 - y) * 20966 / 1872
TOUCH_X(x) = x * 767 / 1404
TOUCH_Y(y) = (1872 - y) * 1023 / 1872
```

### penflow-server direction (hardware to display)

```c
DISP_X(wx) = (int)(wx) * 1404 / 15725
DISP_Y(wy) = 1872 - ((int)(wy) * 1872 / 20966)
```

### Host canvas orientation (landscape hold, power button bottom-left)

```text
ROTATION = 180    MIRROR_X = False    MIRROR_Y = True
```

---

## Build quick-reference

```bash
# All cross-compilation steps run in WSL

# lamp
cd src/lamp && make compile && make install

# genie
cd src/genie && make && make install

# iago
cd src/iago && make && make install

# penflow server (both modes)
cd src/penflow/server
make all          # builds _build/penflow-server and _build/penflow-server-raw
make install      # deploy stroke-mode to RM2
make install-raw  # deploy raw-mode to RM2

# Host tools (Windows Python, no WSL needed)
cd src/penflow/host
pip install pygame keyboard
python penflow_viz.py   # visualizer
python penflow_ink.py   # ink typing
```

---

## File index

```text
src/
  lamp/
    main.cpy                  lamp binary source
    font_strokes.h            generated stroke font
    hershey.h                 old Hershey font (reference)
    text/
      1_ttf_to_json.py        Stage 1: TTF -> glyphs.json
      2_json_to_header.py     Stage 2: glyphs.json -> font_strokes.h
      3_preview.py            Stage 3: preview without device
      glyphs.json             human-editable glyph data
    README.md
  genie/
    main.cpy                  gesture daemon
    gesture_parser.cpy        swipe/tap/palm classifier
    genie.service             systemd unit
    example.conf              sample gesture config
  iago/
    main.cpy                  interactive shape placer
    shapes.cpy                shape classes + to_lamp()
  penflow/
    README.md                 full penflow documentation
    server/
      penflow-server.c        ARM server (stroke + raw mode)
      Makefile
      _build/                 compiled binaries
    host/
      penflow_client.py       StrokeClient module
      penflow_viz.py          pygame visualizer
      penflow_viz_working.py  confirmed-working backup
      penflow_ink.py          Windows Ink recognition + typing
    archive/
      *.c                     early prototype servers (reference only)
  shared/
    string.h / string.cpy     trim/split/join utilities
```
