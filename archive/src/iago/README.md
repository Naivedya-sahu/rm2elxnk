# iago

iago is an interactive shape placer for the reMarkable 2. It overlays
draggable handles on top of the current screen content, lets you position
and size shapes with the pen, and on confirmation writes lamp commands to
stdout. It is built on top of lamp and rmkit, and is written in C++ (.cpy
source processed by okp).

## build and install

Prerequisites (WSL):

```sh
pip install okp>=0.0.50
sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf
```

iago also requires lamp to be installed on the device:

```sh
# lamp must be present at:
/opt/bin/lamp
```

Build the ARM binary:

```sh
make
```

The binary is produced at `_build/iago`.

Deploy to the device (default host `10.11.99.1`):

```sh
make install
```

`make install` copies `_build/iago` to `/opt/bin/iago` on the device.

To target a different device IP:

```sh
make install HOST=<ip>
```

## launching

iago is an interactive foreground process. The intended launch methods are:

**Via genie gesture** (most common) — add a gesture to `/opt/etc/genie.conf`
that pipes iago into lamp:

```ini
gesture=tap
fingers=3
command=/opt/bin/iago | /opt/bin/lamp
```

**Standalone from a terminal:**

```sh
/opt/bin/iago | /opt/bin/lamp
```

iago captures the input device exclusively while running, so it must be
launched in a context where that is safe (not from within a UI that also
reads touch input).

## shape types

Select a shape from the dropdown at the bottom of the screen. The following
types are available:

|Shape|Dropdown label|Description|
|-----|--------------|-----------|
|Line|`line`|Diagonal or arbitrary-angle line between two endpoints. Both endpoints are freely draggable.|
|Horizontal line|`h. line`|Line constrained to horizontal. Only horizontal position of the two endpoints matters; Y is kept equal.|
|Vertical line|`v. line`|Line constrained to vertical. Only vertical position of the two endpoints matters; X is kept equal.|
|Rectangle|`rect`|Axis-aligned rectangle defined by two corner handles.|
|Circle|`circle`|Circle defined by a center handle and a radius handle. The radius is the Euclidean distance between the two handles.|
|Bezier curve|`bezier`|Cubic Bezier curve with four handles: two endpoints and two control points. Adding a second bezier automatically mirrors the first curve's outgoing control point, producing a smooth join.|
|Table|`table`|Grid of rows and columns. Row and column counts are set in Settings. Optional row and column headers can be enabled.|

Multiple shapes can be placed before confirming. Each new shape selected from
the dropdown is added to the scene independently.

## UI interaction

iago displays the current screen content as a frozen background and overlays
shape handles on top of it.

**Handles** are small draggable circles or squares rendered on screen:

- Round handle (circle) — the primary/anchor point of the shape.
- Square handle — the secondary point (size, radius, or second endpoint).
- Bezier shapes additionally show two square control-point handles.

**Dragging handles** repositions or resizes the shape. When snapping is
enabled, handles snap to the nearest grid point on mouse-up.

**Shape dropdown** (labelled `add`) — opens upward from the bottom toolbar.
Select a shape type to add a new instance centered on screen. Previously
placed shapes remain and are all drawn when OK is pressed.

**OK button** — commits all placed shapes. For each shape, iago runs the
corresponding lamp command via `/opt/bin/lamp`, then exits.

**Cancel button** — discards all shapes and exits immediately without
producing any output.

**Settings button** — opens the Settings dialog (see below).

## settings dialog

The Settings dialog is opened with the `settings` button. Changes take
effect when the dialog is closed (either via its button or by tapping
outside it).

**Snapping section:**

|Control|Description|
|-------|-----------|
|Enabled toggle|Turns snap-to-grid on or off. Default: off.|
|Snap grid (mm)|Slider 1–10. Grid spacing in millimetres. Default: 5 mm. When snapping is on, handles jump to the nearest grid intersection on mouse-up, and a dot tracks the nearest grid point during drag.|

**Table section** (applies to table shapes):

|Control|Description|
|-------|-----------|
|Rows slider|Number of rows (1–10). Default: 1.|
|Rows — Header Enabled toggle|Adds an extra half-row-height column header strip to the left of the table.|
|Columns slider|Number of columns (1–10). Default: 1.|
|Columns — Header Enabled toggle|Adds an extra half-row-height row header strip above the table.|

## pipe usage

iago writes lamp commands to stdout and exits. Pipe it directly to lamp:

```sh
/opt/bin/iago | /opt/bin/lamp
```

Each shape produces one lamp command line. For example a line produces:

```text
pen line x1 y1 x2 y2
```

A table produces multiple `pen line` commands (one per grid line). lamp reads
these from stdin and draws them onto the current notebook page.

If the user presses Cancel, iago produces no output and lamp receives EOF
immediately, leaving the page unchanged.

## known issues

**First gesture after launch from genie requires a double gesture.** When
genie launches iago, iago grabs the input device. After iago exits, genie
flushes its gesture state. Because iago consumed the original input event
that triggered the launch, genie does not see the gesture's completion.
The practical effect is that the first gesture after iago closes needs to
be performed twice: for example, a 3-finger tap must be done as a 3-finger
double-tap to register.
