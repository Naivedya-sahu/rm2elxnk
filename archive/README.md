# rm2elxnk

A toolkit for interacting with the reMarkable 2 tablet at the input layer — injecting synthetic pen and touch events, recognizing gestures, placing shapes interactively, and streaming live pen strokes to a Windows host for visualization and handwriting recognition.

## Components at a glance

| Component | Purpose | Language | Location | Status |
|---|---|---|---|---|
| lamp | Synthetic pen/touch/eraser event injector | C++ (okp) | [src/lamp/](src/lamp/) | Done |
| genie | Touch gesture recognizer, systemd daemon | C++ | [src/genie/](src/genie/) | Done |
| iago | Interactive on-device shape placer | C++ | [src/iago/](src/iago/) | Done |
| penflow | Live stroke streaming + handwriting recognition | C + Python | [src/penflow/](src/penflow/) | Testing |

## Architecture

```
reMarkable 2 (10.11.99.1)          Windows Host
+-----------------------------+     +------------------------+
|  lamp        -- inject -->  |     |                        |
|  genie       -- gestures    |     |  penflow_viz           |
|  iago        -- shapes      | TCP |  (pygame visualizer)   |
|  penflow-server ----------->|---->|                        |
|              :2222          |     |  penflow_ink           |
+-----------------------------+     |  (Windows Ink typer)   |
                                    +------------------------+
```

## Device access

- USB RNDIS ethernet: `10.11.99.1`
- SSH: `ssh root@10.11.99.1` (blank password by default)

## Build prerequisites

**WSL cross-compiler (ARM hard-float):**
```sh
sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf
```

**okp transpiler (required for lamp):**
```sh
pip install "okp>=0.0.50"
```

**Windows host tools (required for penflow):**
```sh
pip install pygame keyboard
```

## Quick start

Build and deploy each component in order. Each component's README covers its own build flags, runtime options, and protocol details.

**1. lamp** — build and copy to device:
```sh
cd src/lamp
make
scp lamp root@10.11.99.1:/home/root/
```
See [src/lamp/README.md](src/lamp/README.md).

**2. genie** — build and install as a service:
```sh
cd src/genie
make
scp genie root@10.11.99.1:/home/root/
# Then install the systemd unit on device — see its README
```
See [src/genie/README.md](src/genie/README.md).

**3. iago** — build and copy to device:
```sh
cd src/iago
make
scp iago root@10.11.99.1:/home/root/
```
See [src/iago/README.md](src/iago/README.md).

**4. penflow** — build the server, run the Windows clients:
```sh
# On WSL — build the on-device server
cd src/penflow
make
scp penflow_server root@10.11.99.1:/home/root/

# On device
ssh root@10.11.99.1 './penflow_server'

# On Windows host — visualizer
python penflow_viz.py

# On Windows host — handwriting recognition typer
python penflow_ink.py
```
See [src/penflow/README.md](src/penflow/README.md).

## Repository layout

```
rm2elxnk/
  src/
    lamp/          -- event injector
    genie/         -- gesture daemon
    iago/          -- interactive shape placer
    penflow/       -- stroke streaming + ink recognition
  rmkit/           -- git submodule: external UI/input framework
  rmWacomToMouse/  -- legacy: earlier WACOM-to-PC input tool
  v_alpha/         -- legacy: v1 C prototypes of lamp and genie
```
