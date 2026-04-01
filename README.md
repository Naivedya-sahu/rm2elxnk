# elxnk

reMarkable 2 toolkit: ARM app + gesture daemon + handwriting recognition pipeline.

| Component | Description |
|-----------|-------------|
| **lamp** | Text display app — renders Hershey/TTF strokes on the e-ink screen |
| **genie** | Gesture daemon — maps stylus gestures to configurable actions |
| **penflow** | Ink-to-text pipeline — hybrid OCR + Windows Ink vector recognition |

---

## Prerequisites

### On Windows host
- Python 3.10+ with packages: `pip install pillow keyboard`
- PowerShell 5+ (included in Windows 10/11) — used by penflow recognition engine
- SSH access to reMarkable 2 at `10.11.99.1` (USB cable + developer mode)

### In WSL (Ubuntu 20.04+)
```bash
# Cross-compiler
sudo apt update
sudo apt install gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf

# okp transpiler (converts .cpy dialect to C++)
pip install okp>=0.0.50

# Verify
arm-linux-gnueabihf-g++ --version
okp --version
```

---

## First-time Setup

```bash
# Clone repo
git clone https://github.com/Naivedya-sahu/elxnk.git
cd elxnk

# Build all ARM binaries (run in WSL)
make all

# Deploy to device (device must be connected via USB)
make install HOST=10.11.99.1
```

> **rmkit.h** — `build/rmkit.h` is a pre-generated single-header amalgamation of
> [rmkit](https://github.com/rmkit-dev/rmkit) committed for offline builds.
> To regenerate from source:
> ```bash
> cd rm2elxnk/repo/rmkit && make header
> cp build/rmkit.h /path/to/elxnk/build/rmkit.h
> ```

---

## reMarkable 2 Device Setup

Enable developer mode: **Settings → General → Developer mode**
Default root password: **Settings → Help → Copyright notices**

```bash
# Test SSH connectivity
ssh root@10.11.99.1
```

Service setup for genie (run in WSL after `make install`):
```bash
make -C genie start_service HOST=10.11.99.1
```

---

## Running penflow (Windows host)

```bash
# 1. Start penflow-server-raw on device (from SSH session):
ssh root@10.11.99.1
/opt/bin/penflow-server-raw &

# 2. On Windows host:
cd penflow/host
python penflow_ink.py        # main recognition loop
python penflow_client.py     # optional: display streamed text
```

Environment variables accepted by `penflow_ink.py`:

| Variable | Default | Description |
|----------|---------|-------------|
| `RM_HOST` | `10.11.99.1` | Device IP |
| `COMMIT_PAUSE` | `1.8` | Seconds of pen silence before committing word |

---

## Component Reference

| Component | Binary | Deploy path | Source |
|-----------|--------|-------------|--------|
| lamp | `lamp` | `/opt/bin/lamp` | `lamp/` |
| genie | `genie` | `/opt/bin/genie` | `genie/` |
| penflow server | `penflow-server`, `penflow-server-raw` | `/opt/bin/` | `penflow/server/` |
| penflow host | Python scripts | Windows host | `penflow/host/` |

---

## Architecture Notes

### Coordinate system
WACOM hardware → display pixels:
```
DISP_X = wx * 1404 / 15725
DISP_Y = 1872 - (wy * 1872 / 20966)
```
Portrait hold, power-button top-left: `INK_ROTATION=270, INK_MIRROR_Y=True`

### penflow recognition pipeline
1. Raw server streams all touch events including `p=0` pen-lift events
2. `p=0` events are stroke boundaries (NOT filtered out)
3. After `COMMIT_PAUSE` seconds of silence, collected strokes are recognized
4. Dual recognition: render-to-PNG → Windows.Media.OCR + Microsoft.Ink vector recognizer
5. Results merged: OCR primary for multi-stroke words, vector fallback for isolated letters
6. Personalization in `penflow_personal.py` overrides merge after 3 consistent corrections

### okp transpiler
`.cpy` files are a C++ dialect. okp generates standard `.cpp` then compiles with the
ARM cross-compiler. Intermediate C++ output goes to `../.lamp_cpp/` / `../.genie_cpp/`
(one level up from the component dir) so that `#include "../build/rmkit.h"` resolves
to `build/rmkit.h` at repo root.
