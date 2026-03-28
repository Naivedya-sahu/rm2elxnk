# HANDOFF: Convert rm2elxnk to GitHub Repo

## Context

Working code lives in `rm2elxnk/archive/src/`. The goal is to create a clean GitHub
repo at a new path (e.g., `rm2elxnk/elxnk/` or wherever the user wants) containing
only the four required components. The `repo/` folder (rmkit, rmWacomToMouse clones)
stays completely untouched.

---

## Target Repo Structure

```
elxnk/                          ← new GitHub repo root
├── .gitignore
├── README.md
├── Makefile                    ← root orchestrator (all / lamp / genie / penflow)
│
├── vendor/
│   └── stb/
│       ├── stb.cpp
│       ├── stb_image.h
│       ├── stb_image_resize.h
│       ├── stb_image_write.h
│       └── stb_truetype.h
│
├── shared/                     ← optional: shared .cpy helpers if needed
│   └── string.h
│
├── lamp/
│   ├── Makefile
│   ├── main.cpy
│   ├── font_strokes.h
│   ├── hershey.h
│   ├── C059-Roman.ttf          ← font asset
│   └── text/                   ← font pipeline scripts
│       ├── 1_ttf_to_json.py
│       ├── 2_json_to_header.py
│       └── 3_preview.py
│
├── genie/
│   ├── Makefile
│   ├── main.cpy
│   ├── gesture_parser.cpy
│   ├── example.conf
│   └── genie.service
│
└── penflow/
    ├── server/
    │   ├── Makefile
    │   └── penflow-server.c
    └── host/
        ├── penflow_client.py
        ├── penflow_ink.py          ← MAIN: hybrid OCR + vector recognition
        ├── penflow_personal.py     ← personalization engine
        └── penflow_viz.py
```

---

## Files to Copy (archive/src → elxnk/)

| Source (archive/src/)                          | Destination (elxnk/)                      |
|------------------------------------------------|-------------------------------------------|
| vendor/stb/stb.cpp                             | vendor/stb/stb.cpp                        |
| vendor/stb/stb_image*.h                        | vendor/stb/                               |
| vendor/stb/stb_truetype.h                      | vendor/stb/                               |
| lamp/main.cpy                                  | lamp/main.cpy                             |
| lamp/font_strokes.h                            | lamp/font_strokes.h                       |
| lamp/hershey.h                                 | lamp/hershey.h                            |
| lamp/C059-Roman.ttf                            | lamp/C059-Roman.ttf                       |
| lamp/text/1_ttf_to_json.py                     | lamp/text/                                |
| lamp/text/2_json_to_header.py                  | lamp/text/                                |
| lamp/text/3_preview.py                         | lamp/text/                                |
| lamp/shared/string.h                           | lamp/shared/string.h (keep in lamp/)      |
| genie/main.cpy                                 | genie/main.cpy                            |
| genie/gesture_parser.cpy                       | genie/gesture_parser.cpy                  |
| genie/example.conf                             | genie/example.conf                        |
| genie/genie.service                            | genie/genie.service                       |
| genie/shared/string.h                          | genie/shared/string.h (keep in genie/)    |
| penflow/server/penflow-server.c                | penflow/server/penflow-server.c           |
| penflow/host/penflow_client.py                 | penflow/host/penflow_client.py            |
| penflow/host/penflow_ink.py                    | penflow/host/penflow_ink.py               |
| penflow/host/penflow_personal.py               | penflow/host/penflow_personal.py          |
| penflow/host/penflow_viz.py                    | penflow/host/penflow_viz.py               |

**Do NOT copy:**
- `archive/src/build/rmkit.h` — this is regenerated from the rmkit repo (see setup below)
- `*.bak`, `*.zip`, `diag_*.json`, `corrections.jsonl`, `model.json` — runtime / debug artefacts
- `iago/` — unused component, excluded from repo
- `_build/`, `.lamp_cpp/`, `.genie_cpp/` — generated, excluded by .gitignore

---

## Makefile Path Fix Required

The archive Makefiles reference `../vendor/stb/stb.cpp` and `../build/rmkit.h`.
In the new structure, `vendor/` is at repo root → paths must be updated:

### lamp/Makefile changes:
```makefile
STB_SRC   := ../vendor/stb/stb.cpp       # unchanged — still ../vendor from lamp/
# NOTE: ../.lamp_cpp/ intermediate dir is fine to keep at repo root level
```
The lamp/genie Makefiles use `../vendor/...` — since they sit one level deep inside
`elxnk/lamp/`, `../vendor/` resolves to `elxnk/vendor/` which is correct. **No path
change needed for vendor.**

The build/rmkit.h reference is inside the `.cpy` source files themselves:
```cpp
#include "../build/rmkit.h"
```
In the new repo, create `build/rmkit.h` as the generated header from rmkit repo:
```bash
# In WSL, from repo root:
cp rm2elxnk/archive/src/build/rmkit.h  elxnk/build/rmkit.h
# OR regenerate from rmkit source:
cd rm2elxnk/repo/rmkit && make header && cp build/rmkit.h ../../elxnk/build/rmkit.h
```
Add `build/rmkit.h` to `.gitignore` OR commit it as a pre-generated header for
offline builds.

### penflow/server/Makefile:
No path dependencies on vendor/build — pure C file. No changes needed.

---

## Makefiles to Write

### lamp/Makefile (updated from archive, adjusted HOST default):
Keep identical to `archive/src/lamp/Makefile`. The `../vendor/stb/stb.cpp` and
`../.lamp_cpp/` paths remain correct since lamp/ is one level deep.

### genie/Makefile:
Keep identical to `archive/src/genie/Makefile`. Same reasoning.

### penflow/server/Makefile:
Keep identical to `archive/src/penflow/server/Makefile`.

### Root Makefile (new):
```makefile
# elxnk/Makefile — build all components
# Run from WSL with cross-compiler installed

HOST ?= 10.11.99.1

.PHONY: all lamp genie penflow-server clean install

all: lamp genie penflow-server

lamp:
	$(MAKE) -C lamp HOST=$(HOST)

genie:
	$(MAKE) -C genie HOST=$(HOST)

penflow-server:
	$(MAKE) -C penflow/server HOST=$(HOST)

install:
	$(MAKE) -C lamp install HOST=$(HOST)
	$(MAKE) -C genie install HOST=$(HOST)
	$(MAKE) -C penflow/server install HOST=$(HOST)
	$(MAKE) -C penflow/server install-raw HOST=$(HOST)

clean:
	$(MAKE) -C lamp clean
	$(MAKE) -C genie clean
	$(MAKE) -C penflow/server clean
```

---

## .gitignore (new)

```gitignore
# Build outputs
_build/
*.arm.o

# okp intermediate C++ output
.lamp_cpp/
.genie_cpp/

# Python
__pycache__/
*.pyc
*.pyo

# penflow runtime data (user-specific, not committed)
penflow/host/corrections.jsonl
penflow/host/model.json
penflow/host/habits.json

# Diagnostic artefacts
diag_*.json
diag_*.png
orient/
tmp_*.ps1
tmp_*.json
tmp_*.png

# Build headers (regenerated)
# build/rmkit.h  ← comment out this line if committing rmkit.h for offline builds

# OS
.DS_Store
Thumbs.db
```

---

## README.md Sections Required

The README must cover full install-from-scratch. Include these sections:

### 1. Overview
- reMarkable 2 ARM app + gesture daemon + handwriting recognition pipeline
- Components: lamp (text display app), genie (gesture daemon), penflow (ink-to-text)

### 2. Prerequisites

**On Windows host:**
- Python 3.10+ with packages: `pip install pillow keyboard`
- PowerShell 5+ (included in Windows 10/11) — used by penflow recognition engine
- SSH access to reMarkable 2 at `10.11.99.1` (USB cable + developer mode)

**In WSL (Ubuntu 20.04+):**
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

### 3. First-time Setup

```bash
# Clone repo
git clone https://github.com/YOUR_USER/elxnk.git
cd elxnk

# Build all ARM binaries (run in WSL)
make all

# Deploy to device (device must be connected via USB)
make install HOST=10.11.99.1
```

### 4. reMarkable 2 Device Setup

```bash
# Enable developer mode on device: Settings > General > Developer mode
# Default root password is shown in Settings > Help > Copyright notices

# Test SSH connectivity
ssh root@10.11.99.1
```

Service setup for genie:
```bash
# From WSL after install:
make -C genie start_service HOST=10.11.99.1
```

### 5. Running penflow (Windows host)

```bash
# Start penflow-server-raw on device first (from device SSH):
/opt/bin/penflow-server-raw &

# Then on Windows host:
cd penflow/host
python penflow_ink.py         # main recognition loop
python penflow_client.py      # optional: display streamed text
```

Environment variables accepted by `penflow_ink.py`:
- `RM_HOST` — device IP (default `10.11.99.1`)
- `COMMIT_PAUSE` — seconds of silence before committing word (default `1.8`)

### 6. Component Reference

| Component | Binary | Deploy path | Source |
|-----------|--------|-------------|--------|
| lamp | `lamp` | `/opt/bin/lamp` | `lamp/` |
| genie | `genie` | `/opt/bin/genie` | `genie/` |
| penflow server | `penflow-server`, `penflow-server-raw` | `/opt/bin/` | `penflow/server/` |
| penflow host | Python scripts | Windows host | `penflow/host/` |

---

## Key Architecture Notes (for future sessions)

**Coordinate system:** WACOM hardware coords → display pixels:
- `DISP_X = wx * 1404 / 15725`
- `DISP_Y = 1872 - (wy * 1872 / 20966)`
- Portrait hold, power-button top-left: `INK_ROTATION=270, INK_MIRROR_Y=True`

**penflow recognition pipeline:**
1. Raw server streams all touch events including `p=0` pen-lift events
2. `p=0` events are stroke boundaries (NOT filtered out)
3. After `COMMIT_PAUSE` seconds of silence, collected strokes are recognized
4. Dual recognition: render-to-PNG → Windows.Media.OCR + Microsoft.Ink vector recognizer
5. Results merged: OCR primary for multi-stroke words, vector fallback for isolated letters
6. Personalization in `penflow_personal.py` overrides merge after 3 consistent corrections

**okp transpiler:** `.cpy` files are a C++ dialect. okp generates standard `.cpp` then
compiles with the ARM cross-compiler. The intermediate C++ output goes to `../.lamp_cpp/`
etc. (one level up from the component dir) so that `#include "../rmkit/..."` paths resolve
correctly.

**rmkit.h:** Single-header amalgamation of the rmkit library. Committed in `build/rmkit.h`
for offline builds. To regenerate from the rmkit source (in `rm2elxnk/repo/rmkit/`):
```bash
cd rm2elxnk/repo/rmkit && make header
cp build/rmkit.h /path/to/elxnk/build/rmkit.h
```

---

## Steps for This Session

1. Create `rm2elxnk/elxnk/` directory tree as shown above
2. Copy source files from `archive/src/` per the table above
3. Write root `Makefile` (content given above)
4. Write `.gitignore` (content given above)
5. Confirm lamp/genie Makefiles work as-is (path check: `../vendor/stb/stb.cpp` resolves correctly from `elxnk/lamp/` to `elxnk/vendor/stb/stb.cpp` ✓)
6. Copy `archive/src/build/rmkit.h` to `elxnk/build/rmkit.h`
7. Write `README.md` covering all sections listed above
8. Run `git init` in `elxnk/`, make initial commit
9. Verify `make all` in WSL builds all three components without errors
10. Optional: `git remote add origin` and push if user has a GitHub repo ready

**Do NOT touch:** `rm2elxnk/repo/` (rmkit, rmWacomToMouse clones), `rm2elxnk/archive/`
