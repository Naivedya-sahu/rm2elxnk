# lamp

A command-line tool for injecting synthetic pen, eraser, finger, and gesture
events into the reMarkable 2 Linux input subsystem. Reads one command per line
from stdin and replays them as kernel input events in real time.

---

## Table of Contents

1. [How it works](#how-it-works)
2. [Build prerequisites](#build-prerequisites)
3. [Build steps](#build-steps)
4. [Install to device](#install-to-device)
5. [Command reference](#command-reference)
6. [Coordinate system](#coordinate-system)
7. [Text rendering pipeline](#text-rendering-pipeline)
8. [Usage examples](#usage-examples)
9. [Integration with iago](#integration-with-iago)
10. [Roadmap - stroke streaming to host PC](#roadmap---stroke-streaming-to-host-pc)

---

## How it works

On startup lamp opens `/dev/input/event0`, `event1`, and `event2`. It
identifies the WACOM stylus file descriptor and the multitouch file descriptor
by probing their event capabilities (`input::id_by_capabilities`). It then
reads commands from stdin line by line and writes the appropriate
`input_event` structs directly to those file descriptors.

No rm2fb shim is required. lamp bypasses the display stack entirely and
communicates directly with the kernel input layer. The reMarkable application
(xochitl or any other) receives the events as if a physical pen or finger had
been used.

The source is written in `.cpy` format (the okp dialect of C++) and is
cross-compiled for ARM hard-float (armhf) from a WSL host.

---

## Build prerequisites

All compilation runs inside WSL (Ubuntu recommended). The Windows drive is
accessible at `/mnt/d/...`.

### 1. Install WSL

```powershell
# In PowerShell (admin)
wsl --install
# Restart, then open Ubuntu from Start menu
```

### 2. Install the ARM cross-compiler

```bash
sudo apt update
sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf
```

Verify:

```bash
arm-linux-gnueabihf-g++ --version
# arm-linux-gnueabihf-g++ (Ubuntu ...) 13.x
```

### 3. Install the okp transpiler

okp translates `.cpy` source files to C++ and drives the cross-compiler.

```bash
pip install "okp>=0.0.50"
which okp   # should print ~/.local/bin/okp
```

If `okp` is not on PATH:

```bash
echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.bashrc
source ~/.bashrc
```

### 4. Install fonttools (for text pipeline only)

Required only if you intend to regenerate `font_strokes.h` from a TTF/OTF
font. Not needed to build or run lamp itself.

```bash
pip install fonttools
```

### 5. Set up passwordless SSH to the device

Connect the RM2 via USB, then:

```bash
ssh-copy-id root@10.11.99.1
# enter blank password when prompted
ssh root@10.11.99.1 'echo ok'
```

The default USB IP is `10.11.99.1`. Over Wi-Fi the IP varies; check
Settings > About > Copyright on the device.

---

## Build steps

```bash
# In WSL, from the lamp source directory
cd /mnt/d/Development/Personal/RM_Projects/rm2elxnk/src/lamp

# First time only: build the STB object (image library dependency)
make stb

# Build the lamp binary
make compile

# Output: _build/lamp  (ARM hard-float ELF)
file _build/lamp
# ELF 32-bit LSB executable, ARM, EABI5, dynamically linked
```

To override the cross-toolchain prefix:

```bash
make compile CROSS_TC=arm-linux-gnueabihf
```

### Clean build

```bash
make clean && make stb && make compile
```

---

## Install to device

```bash
# Compiles then SCPs the binary to /opt/bin/lamp on the device
make install

# Override target host (USB IP is default)
make install HOST=192.168.1.50
```

Or copy manually:

```bash
scp -C _build/lamp root@10.11.99.1:/opt/bin/lamp
ssh root@10.11.99.1 'chmod +x /opt/bin/lamp'
```

Verify on device:

```bash
ssh root@10.11.99.1 'echo "pen line 100 100 900 900" | /opt/bin/lamp'
```

---

## Command reference

lamp reads one command per line from stdin. Lines beginning with `#` are
treated as comments and ignored. Empty lines are ignored.

The first token on each line is the **tool** (`pen`, `fastpen`, `erase`,
`fasterase`, `finger`, `swipe`, `sleep`). The second token is the **action**.
Remaining tokens are numeric arguments.

### Pen commands

All coordinates are in display pixels (see [Coordinate system](#coordinate-system)).

| Command | Syntax | Description |
| --- | --- | --- |
| `pen down` | `pen down X Y [pressure]` | Touch pen down at (X, Y). pressure 0-4095, default 4000 |
| `pen move` | `pen move X Y` | Move pen from last position to (X, Y) |
| `pen move` | `pen move OX OY X Y` | Move pen from (OX, OY) to (X, Y) explicitly |
| `pen up` | `pen up` | Lift pen |
| `pen line` | `pen line X1 Y1 X2 Y2` | Draw a straight line from (X1,Y1) to (X2,Y2) |
| `pen rectangle` | `pen rectangle X1 Y1 X2 Y2` | Draw a rectangle outline with opposite corners (X1,Y1) and (X2,Y2) |
| `pen circle` | `pen circle OX OY R` | Draw a circle centred at (OX,OY) with radius R |
| `pen circle` | `pen circle OX OY RX RY` | Draw an ellipse with independent X and Y radii |
| `pen arc` | `pen arc OX OY RX RY A1 A2` | Draw arc centred at (OX,OY), radii RX/RY, from angle A1 to A2 (degrees) |
| `pen roundedrectangle` | `pen roundedrectangle X1 Y1 X2 Y2 R` | Rounded rectangle with opposite corners (X1,Y1)/(X2,Y2) and corner radius R |
| `pen bezier` | `pen bezier X1 Y1 CX1 CY1 X2 Y2` | Quadratic Bezier (6 coordinates) |
| `pen bezier` | `pen bezier X1 Y1 CX1 CY1 CX2 CY2 X2 Y2` | Cubic Bezier (8 coordinates) |
| `pen text` | `pen text OX OY SIZE text...` | Render text using embedded stroke font (see [Text rendering pipeline](#text-rendering-pipeline)) |
| `pen tilt` | `pen tilt TX TY` | Set stylus tilt values (persists until changed or process exits) |

Notes:

- `pen move` with two coordinates uses the position from the last `pen down` or
  `pen move` as the starting point.
- `pen arc`: if A2 < A1, 360 is added to A2 repeatedly until A2 >= A1.
- `pen roundedrectangle`: if R exceeds half the width or half the height it is
  clamped automatically. X1/Y1 and X2/Y2 are sorted internally so order does
  not matter.
- `pen bezier`: the first coordinate pair is the start point. For the cubic
  form the last pair is the end point and the two middle pairs are control
  points.

### fastpen commands

`fastpen` is a drop-in prefix replacement for `pen`. It accepts every action
that `pen` accepts. The only difference is the inter-event sleep used during
move interpolation: `pen` sleeps 10 ms per sync group, `fastpen` sleeps 2 ms.
Use `fastpen` for shapes that need speed over precision, or when you are
chaining many short segments.

```text
fastpen down X Y [pressure]
fastpen move X Y
fastpen move OX OY X Y
fastpen up
fastpen line X1 Y1 X2 Y2
fastpen rectangle X1 Y1 X2 Y2
fastpen circle OX OY R [RY]
fastpen arc OX OY RX RY A1 A2
fastpen roundedrectangle X1 Y1 X2 Y2 R
fastpen bezier X1 Y1 ... X2 Y2
fastpen text OX OY SIZE text...
fastpen tilt TX TY
```

Internally, arc and circle tracing always uses `fastpen move` regardless of
whether you invoke the containing command as `pen` or `fastpen`.

### Eraser commands

The eraser uses the `BTN_TOOL_RUBBER` event code instead of `BTN_TOOL_PEN`.
Default pressure for eraser down is 2048.

| Command | Syntax | Description |
| --- | --- | --- |
| `erase down` | `erase down X Y [pressure]` | Eraser tip touch down at (X, Y) |
| `erase move` | `erase move X Y` | Move eraser from last position to (X, Y) |
| `erase move` | `erase move OX OY X Y` | Move eraser from (OX, OY) to (X, Y) explicitly |
| `erase up` | `erase up` | Lift eraser |
| `erase line` | `erase line X1 Y1 X2 Y2` | Erase along a straight line |
| `erase circle` | `erase circle OX OY RX RY` | Erase a circle or ellipse |
| `erase rectangle` | `erase rectangle X1 Y1 X2 Y2` | Erase a rectangle outline |

### fasterase commands

`fasterase` is to `erase` what `fastpen` is to `pen`: identical actions, 2 ms
inter-event sleep instead of 10 ms.

```text
fasterase down X Y [pressure]
fasterase move X Y
fasterase move OX OY X Y
fasterase up
fasterase line X1 Y1 X2 Y2
fasterase circle OX OY RX RY
fasterase rectangle X1 Y1 X2 Y2
```

Internally, eraser circle tracing always uses `fasterase move`.

### Finger / touch commands

Finger events use the multitouch (MT) protocol. Only a single finger slot is
managed; for multi-finger gestures use the swipe commands.

| Command | Syntax | Description |
| --- | --- | --- |
| `finger down` | `finger down X Y` | Touch finger down at (X, Y) |
| `finger move` | `finger move X Y` | Move finger from last position to (X, Y) |
| `finger move` | `finger move OX OY X Y` | Move finger from (OX, OY) to (X, Y) explicitly |
| `finger up` | `finger up` | Lift finger |

### Swipe gestures

Swipes are pre-programmed two-point finger gestures. They are implemented as
finger_up, finger_move over 20 interpolation steps, finger_up, followed by a
100 ms pause.

| Command | Start point | End point | Description |
| --- | --- | --- | --- |
| `swipe left` | (200, 500) | (1000, 500) | Horizontal swipe left |
| `swipe right` | (1000, 500) | (200, 500) | Horizontal swipe right |
| `swipe up` | (500, 800) | (500, 200) | Vertical swipe up |
| `swipe down` | (500, 200) | (500, 800) | Vertical swipe down |

### Sleep / timing

| Command | Description |
| --- | --- |
| `sleep on` | Enable automatic timed delays between commands |
| `sleep off` | Disable automatic timed delays |
| `sleep N` | Sleep N milliseconds (1-10000). Only executes if sleep is currently on |

`sleep on` / `sleep off` toggle the global `bsleep` flag. When `bsleep` is
off the `sleep N` command is a no-op. Sleep is off by default.

### Environment variables

Set these before running lamp. They cannot be changed via stdin.

| Variable | Default | Description |
| --- | --- | --- |
| `LAMP_MOVE_PTS` | `500` | Number of interpolation steps for `pen move` and `erase move`. Higher values produce smoother strokes at the cost of speed. |

Example:

```bash
LAMP_MOVE_PTS=100 lamp < commands.txt
```

---

## Coordinate system

All lamp commands use **display pixel coordinates**. The display is 1404x1872
pixels with the origin at the top-left corner.

```text
(0,0) ----------- (1403,0)
  |                    |
  |   reMarkable 2     |
  |   display          |
  |                    |
(0,1871) ------- (1403,1871)
```

Lamp converts display coordinates to the two underlying hardware spaces
internally. You never need to use hardware coordinates in lamp commands.

| Space | X range | Y range | Notes |
| --- | --- | --- | --- |
| Display (lamp commands) | 0 - 1403 | 0 - 1871 | Origin top-left, Y increases downward |
| WACOM hardware (pen/eraser) | 0 - 15725 | 0 - 20966 | Y is inverted relative to display |
| Multitouch hardware (finger) | 0 - 767 | 0 - 1023 | Y is inverted relative to display |

The conversion macros in `main.cpy`:

```c
#define DISPLAYWIDTH  1404
#define DISPLAYHEIGHT 1872
#define WACOM_X_MAX   15725.0
#define WACOM_Y_MAX   20966.0
#define MT_X_MAX      767.0
#define MT_Y_MAX      1023.0

#define PEN_X(x)   (int((x) * WACOM_X_MAX / DISPLAYWIDTH))
#define PEN_Y(y)   (int((DISPLAYHEIGHT - (y)) * WACOM_Y_MAX / DISPLAYHEIGHT))
#define TOUCH_X(x) (int((x) * MT_X_MAX / DISPLAYWIDTH))
#define TOUCH_Y(y) (int((DISPLAYHEIGHT - (y)) * MT_Y_MAX / DISPLAYHEIGHT))
```

Hardware note: the WACOM tablet reports its X axis along the physical long
edge of the device and its Y axis along the short edge. In `pen_down` the
code assigns `PEN_X(x)` to `ABS_Y` and `PEN_Y(y)` to `ABS_X`. This axis
swap is intentional and matches the WACOM hardware orientation on the RM2.

---

## Text rendering pipeline

Text rendering is a three-stage offline pipeline. The device binary embeds all
stroke data at compile time; no font files are needed on the device at runtime.

```text
TTF/OTF font file
      |
      v
text/1_ttf_to_json.py  -->  text/glyphs.json       (human-editable)
                                    |
                                    v
                        text/2_json_to_header.py  -->  font_strokes.h
                                                              |
                                                              v
                                                        make compile
                                                              |
                                                              v
                                                      _build/lamp  (font embedded)
```

### Prerequisites

```bash
pip install fonttools
```

### Stage 1: Font to JSON

`text/1_ttf_to_json.py` loads a TTF or OTF font, extracts glyph outlines for
ASCII characters 32-126, flattens all Bezier curves to polyline segments using
De Casteljau subdivision, normalizes coordinates so cap-height equals 21 units,
and writes `text/glyphs.json`.

```bash
cd src/lamp/text

# No argument: auto-downloads URW Century Schoolbook C059-Roman (OFL license)
python 1_ttf_to_json.py

# Use a local font file
python 1_ttf_to_json.py /path/to/MyFont.ttf

# Smoother curves (lower tolerance = more points, slower drawing on device)
python 1_ttf_to_json.py MyFont.ttf --tolerance 0.8

# Extract only specific characters
python 1_ttf_to_json.py --chars 'ABCabc0123 .,!?'

# Write to a non-default output path
python 1_ttf_to_json.py MyFont.ttf --output /tmp/myglyphs.json
```

Output: `text/glyphs.json`

`glyphs.json` is intentionally human-readable and human-editable. Each glyph
entry looks like:

```json
{
  "char": "A",
  "code": 65,
  "lbearing": 1,
  "rbearing": 18,
  "contours": [
    [[1,0],[9,21],[17,0]],
    [[4,7],[14,7]]
  ]
}
```

`contours` is a list of independent polyline strokes. Each contour becomes a
separate pen-down / move / pen-up sequence at render time. You can add, remove,
or edit contours by hand to fix any glyph before proceeding to stage 2.

Coordinate conventions inside `glyphs.json`:

- X increases to the right.
- Y increases upward, with the origin at the baseline-left of the glyph.
- Cap height is 21 units.
- `pen text` scales coordinates by `size / 21.0`, so `size 40` produces
  uppercase letters approximately 40 display pixels tall.

### Stage 2: JSON to C++ header

`text/2_json_to_header.py` reads `glyphs.json` and emits `font_strokes.h`, a
pure C++ header that `main.cpy` includes at compile time. The header contains
per-glyph signed-byte arrays, a `stroke_font` lookup table, and the
`pen_draw_text` function.

```bash
cd src/lamp/text

# Default: reads glyphs.json, writes ../font_strokes.h
python 2_json_to_header.py

# Explicit paths
python 2_json_to_header.py glyphs.json --output ../font_strokes.h
```

After regenerating `font_strokes.h`, rebuild lamp:

```bash
make compile
```

### Stage 3: Preview lamp commands without the device

`text/3_preview.py` reads `glyphs.json` and emits the exact lamp command
sequence that `pen text` would produce, to stdout or a file. Use it to
inspect output or pipe it directly to the device.

```bash
# Print lamp commands to stdout
python text/3_preview.py "Hello World"

# Custom position and size
python text/3_preview.py "Hello" --x 200 --y 900 --size 50

# Write to file
python text/3_preview.py "Hello" --output /tmp/hello.lamp

# Pipe directly to device
python text/3_preview.py "Hello" | ssh root@10.11.99.1 lamp

# Count commands generated
python text/3_preview.py "Hello" | wc -l
```

Options: `--x INT`, `--y INT`, `--size INT`, `--json PATH`, `--output PATH`,
`--pipe`.

### pen text command (on-device)

Once lamp is compiled and installed, text rendering works as a single lamp
command:

```text
pen text OX OY SIZE text...
```

- `OX`, `OY` - baseline-left origin of the first character in display pixels
- `SIZE` - font size in Hershey units (21 = cap-height in pixels)
- `text...` - everything after SIZE including spaces

Example:

```bash
echo 'pen text 100 900 40 Hello World' | ssh root@10.11.99.1 lamp
```

---

## Usage examples

### Draw a line

```bash
echo 'pen line 100 100 900 900' | ssh root@10.11.99.1 lamp
```

### Draw a rectangle

```bash
echo 'pen rectangle 200 200 1200 1600' | ssh root@10.11.99.1 lamp
```

### Draw a circle

```bash
echo 'pen circle 702 936 200' | ssh root@10.11.99.1 lamp
```

### Draw a rounded rectangle

```bash
echo 'pen roundedrectangle 100 100 800 600 50' | ssh root@10.11.99.1 lamp
```

### Draw a cubic Bezier curve

```bash
echo 'pen bezier 100 900 300 200 700 200 900 900' | ssh root@10.11.99.1 lamp
```

### Write text

```bash
echo 'pen text 100 500 50 Hello reMarkable' | ssh root@10.11.99.1 lamp
```

### Multi-command script via pipe

```bash
printf 'pen rectangle 200 200 1200 1600\npen line 200 200 1200 1600\n' \
  | ssh root@10.11.99.1 lamp
```

### Pipe a command file

```bash
# On device directly
lamp < commands.lamp

# From host over SSH
cat commands.lamp | ssh root@10.11.99.1 lamp
```

### Use a script with comments

```text
# commands.lamp
# Draw a border and diagonal
pen rectangle 50 50 1354 1822
pen line 50 50 1354 1822

# Write a label
pen text 100 1750 30 Generated by lamp
```

```bash
cat commands.lamp | ssh root@10.11.99.1 lamp
```

### Swipe to turn page

```bash
echo 'swipe left' | ssh root@10.11.99.1 lamp
```

### Erase a region

```bash
echo 'erase rectangle 200 200 800 600' | ssh root@10.11.99.1 lamp
```

### Use LAMP_MOVE_PTS for faster output

```bash
LAMP_MOVE_PTS=50 lamp < fast_sketch.lamp
```

---

## Integration with iago

iago is the companion shape-placement GUI for the RM2. It lets you drag and
position shapes interactively on the device screen. When you confirm a shape,
iago outputs one or more lamp commands to stdout.

To use iago as a lamp command source:

```bash
# Install iago on device
scp -C _build/../iago/_build/iago root@10.11.99.1:/opt/bin/iago

# Run iago; its stdout becomes lamp's stdin
ssh root@10.11.99.1 '/opt/bin/iago | /opt/bin/lamp'
```

Shapes iago can place: line, horizontal line, vertical line, rectangle,
circle, Bezier curve, table.

You can also capture iago output to a file for replay:

```bash
ssh root@10.11.99.1 '/opt/bin/iago' > captured.lamp
cat captured.lamp | ssh root@10.11.99.1 lamp
```

---

## Roadmap - stroke streaming to host PC

The next phase replaces the one-shot stdin model with a persistent bidirectional
stream between the RM2 and a host PC. The goal is to capture live pen strokes
as they happen and forward the raw event data to the host for processing,
storage, or display in real time.

### Architecture

```text
reMarkable 2                        Host PC
------------                        -------
/dev/input/eventN --> lamp-server --> TCP:2222 --> stroke_client.py
   (WACOM events)    (on-device)                   (Python / any)
                                                        |
                                                   stroke data
                                                   JSON lines
```

### Planned components

**`lamp-server` (on-device, C++)**

- Reads raw `input_event` structs from the WACOM and touch fds continuously
- Reconstructs strokes: groups events between pen down and pen up
- Serializes each completed stroke as a JSON line
- Streams over TCP port 2222
- Runs as a background daemon on the device
- Also accepts stdin lamp commands (backwards compatible with current workflow)

**`stroke_client.py` (on host)**

- Connects to `root@10.11.99.1:2222`
- Deserializes stroke JSON lines
- Provides hooks: `on_stroke(pts)`, `on_lift()`
- Can forward strokes back as lamp commands (loopback drawing)
- Can save to SVG, PDF, or custom format

### Data format (planned)

Each stroke is a newline-delimited JSON object:

```json
{"type":"stroke","tool":"pen","pts":[[702,934,3800],[704,936,3820]]}
{"type":"lift","tool":"pen"}
{"type":"touch","fingers":[[x,y],[x,y]]}
```

Coordinates are in display pixel space (0-1403, 0-1871). Pressure range is
0-4095.

### Build targets (planned)

```bash
make server          # builds _build/lamp-server
make install-server  # scp to /opt/bin/lamp-server, installs systemd unit
```

### Status

Not yet implemented. Current lamp is stdin-only (one-shot mode).
The server component is the next milestone.
