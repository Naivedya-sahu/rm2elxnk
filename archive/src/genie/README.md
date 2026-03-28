# genie

genie is a gesture recognition daemon for the reMarkable 2. It runs as a
systemd service, reads multitouch events from the touch panel, classifies
them as swipes or taps, and executes a shell command for each matched
gesture. Gestures and their commands are fully user-configurable through a
plain-text config file. The binary is written in C++ (.cpy source processed
by okp).

## build and install

Prerequisites (WSL):

```sh
pip install okp>=0.0.50
sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf
```

Build the ARM binary:

```sh
make
```

The binary is produced at `_build/genie`.

Deploy to the device (default host `10.11.99.1`):

```sh
make install
```

`make install` does three things:

1. Copies `_build/genie` to `/opt/bin/genie` on the device.
2. Copies `example.conf` to `/opt/etc/genie.example.conf` on the device.
3. Copies `genie.service` to `/etc/systemd/system/` and reloads systemd.

To target a different device IP:

```sh
make install HOST=<ip>
```

## configuration file

The config file is `/opt/etc/genie.conf`. It is a sequence of gesture
blocks separated by one or more blank lines. Each block defines one gesture.
All keys must be lowercase. Comments begin with `#` and are ignored. The
order of keys within a block does not matter.

### common keys (all gesture types)

|Key|Values|Required|Description|
|---|------|--------|-----------|
|`gesture`|`swipe` or `tap`|yes|Gesture type.|
|`command`|any shell string|yes|Shell command to run when the gesture fires. Runs in the background (`command &`).|
|`fingers`|integer|no|Number of simultaneous fingers required. Omit to match any finger count.|
|`zone`|`x1 y1 x2 y2`|no|Screen rectangle where the gesture's start point must fall. Four space-separated floats in the range 0.0–1.0. `0 0 1 1` is the full screen (default). `0 0` is the top-left corner.|

Zone coordinates are normalized: `0.0` is the left/top edge of the 1404x1872
display and `1.0` is the right/bottom edge. They are converted to pixel
coordinates at startup using the display dimensions.

### swipe-specific keys

|Key|Values|Description|
|---|------|-----------|
|`direction`|`up`, `down`, `left`, `right`|Required for swipe. Direction the fingers must travel. `up` means toward the top of the device.|
|`distance`|pixels (float)|Minimum travel distance before the gesture fires. Values in the range 100–800 are typical.|

### tap-specific keys

|Key|Values|Description|
|---|------|-----------|
|`duration`|seconds (float)|Minimum time fingers must be held down before activation. `0.5` means hold for half a second. Omit for an immediate tap.|

### parsing rules

- Blocks are delimited by blank lines. A trailing block at end-of-file is
  also processed even without a trailing blank line.
- Values containing `=` are supported: the parser splits on the first `=`
  only, so `command=echo a=b` works correctly.
- There is no quoting or escaping syntax for values.
- An unknown `gesture=` value is logged and ignored.

## example configuration

```ini
# Launch iago shape placer: 3-finger tap anywhere
gesture=tap
fingers=3
command=/opt/bin/iago | /opt/bin/lamp

# Toggle Wi-Fi: 2-finger swipe down from the top strip
gesture=swipe
direction=down
fingers=2
zone=0 0 1 0.05
distance=150
command=systemctl toggle wpa_supplicant

# Open terminal: 1-finger swipe up on the left edge
gesture=swipe
direction=up
fingers=1
zone=0 0 0.08 1
distance=200
command=tilem &

# Long-press right edge: bring up a menu after 1-second hold
gesture=tap
fingers=1
zone=0.92 0 1 1
duration=1.0
command=/home/root/scripts/context_menu.sh
```

## service setup

The service unit file is at `src/genie/genie.service` and is installed to
`/etc/systemd/system/genie.service` by `make install_service`. It runs
`/opt/bin/genie /opt/etc/genie.conf` and restarts on failure.

Enable and start the service:

```sh
systemctl enable genie
systemctl start genie
systemctl status genie
```

View logs:

```sh
journalctl -u genie
journalctl -u genie -f   # follow
```

To add supplemental gesture files without editing the main config, place
them in `/opt/etc/genie.conf.d/`. Files in that directory are read in
alphabetical order after `/opt/etc/genie.conf`.

## environment variables

|Variable|Description|
|--------|-----------|
|`RMKIT_PALM_SIZE`|Integer. Overrides the minimum touch contact area treated as a palm and filtered out. Decrease to be less aggressive; increase to filter more contacts.|
|`RMKIT_PALM_DEBUG`|Set to any non-empty value to enable palm-size debug logging. Useful for tuning `RMKIT_PALM_SIZE`.|

Palm filtering is always active (`filter_palm_events = true`). Stylus events
are not monitored (saves CPU).

## known behaviour

**First gesture after iago launch requires a double gesture.** When genie
launches iago, iago grabs the input device exclusively. After iago exits,
genie calls `reset_gestures()` to flush pending state. However the very
first gesture that launched iago was consumed by iago's input grab, so genie
did not see its completion. The next gesture fires correctly. In practice,
if you launched iago with a 3-finger tap you must perform two 3-finger taps
to re-trigger it the first time after iago closes.

## integration with iago and lamp

A common workflow:

```ini
# genie.conf
gesture=tap
fingers=3
command=/opt/bin/iago | /opt/bin/lamp
```

genie fires on the 3-finger tap, starts iago. The user places shapes
interactively. When they press OK, iago writes lamp commands to stdout, which
is piped directly into lamp. lamp draws the shapes onto the reMarkable
notebook page. If the user presses Cancel, iago exits silently with no output.
