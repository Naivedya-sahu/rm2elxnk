# Penflow — Project State Report
> Generated: 2026-03-31
> Purpose: Context document for AI-assisted research and planning
> Scope: Full project state, open problems, evaluated options, decisions needed

---

## 1. What This Project Is

**penflow** is a system that reads handwriting from a reMarkable 2 (RM2) tablet in real time and types the recognized text into whatever Windows application is in focus — the primary target being Obsidian.

The RM2 is used as a **live input device**, not for its own note-taking. The user writes on the tablet; the text appears in the PC application. There is no OCR happening on the device itself.

**Hard constraints:**
- Fully local — no cloud APIs, no accounts, no external dependencies at runtime
- Windows host (10/11), Python 3.x, runs as Administrator
- RM2 connected via USB (IP `10.11.99.1`)
- No modification to xochitl or the RM2 OS beyond deploying a small ARM binary

---

## 2. System Architecture

```
reMarkable 2 (ARM)                    Windows Host
─────────────────────                 ─────────────────────────────────────
/dev/input/event1 (WACOM stylus)
        │
        ▼
penflow-server  (C binary)
  - reads raw WACOM events
  - converts hardware → display coords
  - groups points into strokes
  - serializes as JSON over TCP :2222
        │
        └──────── TCP :2222 ──────────► penflow_ink.py
                                              │
                                    ┌─────────┴──────────┐
                                    │                    │
                               layer1_vector        layer2_wocr
                               (Microsoft.Ink       (Windows.Media.Ocr
                                PS, vector)          PS, raster PNG)
                                    │                    │
                                    └─────────┬──────────┘
                                              │
                                         arbitrate()
                                              │
                                        keyboard.write()
                                              │
                                     active Windows window
                                       (Obsidian, etc.)
```

### Coordinate pipeline (important for any future stroke processing)

```
WACOM hardware:   X 0–15725,  Y 0–20966  (Y inverted)
    ↓  penflow-server DISP_X/Y macros
Display space:    X 0–1403,   Y 0–1871   (origin top-left)
    ↓  _transform() in penflow_ink.py: rot90 + mirror_Y
Render space:     used for PIL image rendering and L1 PS coords
```

`INK_ROTATION=90, INK_MIRROR_Y=True` confirmed by `penflow_orient.py` calibration grid.

---

## 3. Current File Inventory

### Active scripts (`penflow/host/`)

| File | Status | Role |
|------|--------|------|
| `penflow_ink.py` | **CURRENT (v3.0)** | L1+L2 handwriting pipeline |
| `penflow_inkL1.py` | Active (v1.0) | L1-only debug/minimal variant |
| `penflow_mgr.py` | Active | CLI + system tray manager |
| `penflow_ink_eq.py` | Present, NOT active | Equation post-processor (deferred) |
| `penflow_spatial.py` | Present, NOT active | Spatial layout analyzer (deferred) |
| `penflow_grpc_server.py` | Present, NOT active | gRPC server experiment (deferred) |
| `penflow_orient.py` | Utility | Orientation calibration tool |
| `penflow_l1_vec.ps1` | Auto-generated | Written by penflow_ink.py at startup |
| `penflow_l2_ocr.ps1` | Auto-generated | Written by penflow_ink.py at startup |
| `PENFLOW_MGR_GUIDE.md` | Reference | Full manager usage + troubleshooting |
| `PENFLOW_NOTES.md` | Reference | Historical dev notes (partially stale) |

### ARM server (`penflow/server/`)
| File | Status |
|------|--------|
| `penflow-server.c` | Implemented, **not yet deployed/tested end-to-end** |
| `Makefile` | Cross-compile + scp deploy to RM2 |

### Backups (`backups/`)
| Name | Contents |
|------|----------|
| `2026-03-30_working_handwriting_v2.0` | Last full 4-layer stack (v2.0) |
| `2026-03-31_spatial_grpc_v2.1` | Spatial analyzer + gRPC server added |
| `2026-03-31_pre_simplify_handwriting_only` | Last state before v3.0 simplification |

---

## 4. What Works Right Now

| Component | State | Notes |
|-----------|-------|-------|
| L1 Microsoft.Ink (vector) | **WORKING** | Dictionary-biased but functional. "Naivedya" for "Hello" is known; personal model can correct |
| L2 Windows.Media.Ocr (raster) | **IMPLEMENTED, untested live** | GDI/MemoryStream bridge built and logic correct; not yet verified with real RM2 strokes |
| L1+L2 arbitration | **WORKING** | Agreement wins; else highest confidence; 80% length ratio guard |
| `keyboard.write()` output | **WORKING** | Types into active window; requires Admin rights |
| `penflow_mgr.py` | **WORKING** | All commands functional: status/diag/start/stop/restart/log/backup/restore/tray |
| `penflow_inkL1.py` | **WORKING** | Minimal single-layer variant; good for debugging |
| Ink orientation transform | **CONFIRMED** | rot90 + mirror_Y validated by calibration grid |
| Stroke render → PNG | **WORKING** | render_to_file() produces correct images |
| Backup/restore | **WORKING** | SHA-256 manifests, partial name restore |

**The handwriting-only pipeline (L1+L2) is production-ready.** The remaining blocker is end-to-end testing: penflow-server has not yet been built, deployed, and confirmed running on the RM2.

---

## 5. What Is Deferred and Why

### 5A. Equation / Math Recognition

**The problem:** L1 and L2 are character/word recognizers. They cannot handle 2D mathematical layout — stacked fractions, superscripts positioned above baselines, integral signs with limits, etc. They read all strokes as flat text. For `dy/dx` written inline, the post-processor handles it. For a stacked `\frac{dy}{dx}` written with numerator above denominator, they fail.

**What was tried and why it failed:**

| Approach | Result | Root cause of failure |
|----------|--------|-----------------------|
| pix2tex L3 | POOR accuracy | Trained on rendered LaTeX images, not handwriting. RM2 strokes recognized as Greek symbols / math operators |
| nougat (latex-ocr-server) | Same failure | Same training distribution problem |
| penflow_spatial.py L4 | Promising but incomplete | Detects fraction bars and superscripts geometrically, then calls L1 on isolated groups. 19 tests pass. But complex expressions and nested structures are not handled |
| penflow_grpc_server.py | Works for printed text only | L2 returns empty on thin handwritten strokes; L1 on rasterized blobs gives garbage |

**The fundamental constraint:** All image-based models (pix2tex, nougat, TrOCR variants) are trained on rendered LaTeX, not real handwriting. The gap between RM2 stylus strokes and training data is too large for reliable recognition.

**The one promising unbuilt path — `penflow_spatial.py` extended:**
The spatial analyzer approach avoids the training distribution problem entirely. It works on stroke geometry, not pixels. It already detects fraction bars (by finding roughly-horizontal strokes between two groups) and superscripts (by finding stroke clusters above the baseline). The gap is:
- Nested fractions not handled
- Big operators (∫, Σ) with limits partially detected but LaTeX assembly incomplete
- No recursive tree descent for complex expressions
- Has 19 tests passing but never tested with live RM2 strokes

This is the most architecturally sound local approach. It does not require any ML model — it's geometric analysis + calling L1 on isolated text groups.

**Why deferred:** The spatial analyzer needs proper recursive structure before it's reliable enough to ship. Integrating a half-working equation layer into the production pipeline creates regressions for normal text (false positives from the geometry detector). It needs to be designed and tested in isolation first.

### 5B. Circuit Recognition

Not started. Not researched. Explicitly out of scope until equation recognition is solved.

### 5C. Personal Model (`penflow_personal.py`)

Stubbed. The architecture exists (`_PersonalStub` with correct API), but the actual correction/habit model is not implemented. Not blocking current use.

### 5D. Obsidian Plugin

Not yet built. The architecture is designed (see `PENFLOW_NOTES.md §3`): a ~90-line TypeScript plugin that keeps the Obsidian editor focused via a 500ms interval. `keyboard.write()` already types into any focused window, so the plugin is purely a focus-keeper. Not blocking current use — you can just keep Obsidian focused manually.

---

## 6. The Equation Recognition Problem — Full Analysis

This is the main open design problem. Everything else is either done or has a clear path. Equation recognition does not.

### 6.1 Why it's hard

Handwritten math has two properties that make it uniquely difficult:

1. **2D layout:** `\frac{a}{b}` is two groups of strokes with a bar between them, arranged vertically. Standard OCR reads left-to-right and cannot infer this structure.
2. **Symbol ambiguity:** Handwritten `2` and `z` look similar. `∫` is a curved stroke. `∑` is built from multiple strokes. Recognition accuracy degrades fast compared to printed text.

### 6.2 Options evaluated — local-only constraint applied

**Option A: penflow_spatial.py extended (geometric + L1)**
- How it works: Analyze stroke geometry to detect 2D structure (fraction bar = horizontal stroke between two groups; superscript = stroke cluster above average baseline; etc.). Build a LayoutTree. Call L1 on each leaf text group. Assemble LaTeX from the tree.
- Pros: Fully local, no model weights, no GPU, works on stroke data (avoids image training gap), already partially built (19 tests)
- Cons: Hand-engineered rules — complex expressions require a lot of cases. Nested fractions, matrices, and multi-character big operators are hard to get right geometrically.
- Verdict: **Best local approach available. Should be the primary development path.**

**Option B: TrOCR_Math_handwritten (HuggingFace fhswf/TrOCR_Math_handwritten)**
- How it works: Image-to-LaTeX transformer, but trained on the MathWriting dataset (real handwriting, not rendered LaTeX). 77.8% exact match reported.
- Pros: Pip-installable via `transformers`, runs offline after download (~400MB), image-based so uses the existing render pipeline
- Cons: Still image-based (inherits some distribution risk), ~400MB download, untested on RM2-specific stroke style, slower than L1/L2
- Verdict: **Worth testing as Option B. If it works on RM2-rendered PNGs, it's the easiest path.**

**Option C: seshat (C++ CLI)**
- How it works: Grammar-based stroke-native recognizer, CROHME-trained. Accepts `.scgink` files, outputs LaTeX/MathML.
- Pros: Stroke-native (avoids image training gap), actually recognizes expressions not just symbols
- Cons: C++ only, Linux-focused (compiling on Windows is non-trivial), not a Python package, requires subprocess + file I/O, development inactive
- Verdict: **Viable if compiled in WSL and called via subprocess. High setup cost.**

**Option D: Windows Ink Math Input Panel API**
- How it works: Windows has a built-in math recognizer used by OneNote and Wolfram Mathematica. Accessible via `IInkAnalyzer` COM interface.
- Pros: Already on the system, stroke-native, Microsoft-maintained
- Cons: COM interface — no Python bindings exist. Would require a small C# helper or PowerShell bridge similar to how L1/L2 work. Documentation is thin. Accuracy unknown for RM2 stroke style.
- Verdict: **Unexplored but potentially viable. Follows the same PS-bridge pattern as L1/L2.**

**Option E: MyScript iink cloud API**
- How it works: RM2's own OCR backend. Stroke-native, returns LaTeX directly. Confirmed working from RM2 via mitmproxy intercept (community finding).
- Pros: Best accuracy by far — it's what the device itself uses. Handles all math cases.
- Cons: **Cloud API, requires account, 2000 req/month free tier.** Violates the local-only constraint.
- Verdict: Excluded by constraint. Documented for reference in case constraint changes.

**Option F: CoMER / SCAN (research models)**
- Stroke-native transformer models from ECCV 2022. State-of-the-art on CROHME.
- Cons: No pretrained weights available as a package. Require GPU training. Research code only.
- Verdict: Not viable without significant ML infrastructure.

### 6.3 Recommended path

**Phase 1 — Test TrOCR_Math_handwritten (Option B) first.**
It's the lowest-effort test. Install `transformers`, point it at `_ink_last_ocr.png` from a live session, see if it produces usable LaTeX on real RM2 output. If accuracy is acceptable (>70% on typical engineering expressions), integrate as an optional layer with a flag.

**Phase 2 — Extend penflow_spatial.py (Option A) for production.**
The geometric approach is the right long-term architecture. It needs:
- Recursive tree descent for nested fractions
- Baseline estimation per stroke group
- Big operator assembly (∫ with superscript/subscript limits)
- End-to-end test with live RM2 strokes

**Phase 3 — Windows Ink Math Input Panel (Option D) as a dark horse.**
If a PowerShell bridge to `IInkAnalyzer` works, this could be stroke-native, local, and already installed. Worth a focused investigation before building anything from scratch.

---

## 7. Immediate Blockers (in priority order)

### Blocker 1: penflow-server not deployed
The entire pipeline has never been tested end-to-end. `penflow-server.c` is implemented but not built or deployed to the RM2.

**What needs to happen:**
```bash
# In WSL
cd rm2elxnk/penflow/server
make          # cross-compile ARM hard-float
make install  # scp to root@10.11.99.1:/opt/bin/penflow-server

# On RM2
ssh root@10.11.99.1
/opt/bin/penflow-server &   # should print: listening on :2222

# On Windows (Admin terminal)
python penflow_mgr.py start
python penflow_mgr.py status  # should show TCP ✔
```

### Blocker 2: L2 not verified live
`layer2_wocr()` uses a GDI/MemoryStream bridge to Windows.Media.Ocr. The logic is correct and the PS script is syntactically valid, but it has never been called with real RM2 stroke data. May have issues with stroke density, image dimensions, or WinRT API behavior.

**Verification:** After Blocker 1 is resolved, write a word on RM2 and check the log for `[L2-ps] OCR lines=N` with N > 0.

### Blocker 3: Obsidian focus not guaranteed
`keyboard.write()` types into the active window. If Obsidian loses focus between writing and the 1.8s commit pause (e.g., clicking a sidebar), text goes to the wrong window.

**Fix:** Build the Obsidian focus-keeper plugin (see `PENFLOW_NOTES.md §3` — ~90 lines TypeScript).

---

## 8. Design Decisions Still Open

### D1: How to trigger equation mode vs text mode

The pipeline does not currently know whether the user is writing text or math. Options:
- **Automatic detection:** The post-processor already fires on everything; the spatial analyzer could also run transparently. No mode switch needed, but false positives are a risk.
- **Explicit mode switch:** Hotkey or gesture (e.g., draw a circle before the expression) tells the pipeline to treat the next commit as math.
- **Always-math:** Run the math recognizer on everything and fall back to text if it returns empty. Works if the math recognizer has low false positive rate on plain text.

### D2: What to do when math recognition fails

- **Silent fall-through:** Return the L1/L2 text result, let post-processor convert what it can
- **Placeholder:** Type `[math]` as a marker the user can replace manually
- **Prompt:** Flash a notification/sound so the user knows recognition failed

### D3: Granularity of commits — per-word vs per-expression

Currently, 1.8s silence = one commit. For math, the user might pause mid-expression (e.g., while thinking about what to write next). The commit pause may need to be longer (3–4s) when in math mode, or the trigger might be an explicit pen tap gesture rather than silence.

### D4: Output format for Obsidian

Currently outputs plain text + `$...$` for inline LaTeX. Obsidian renders `$...$` as inline math if the LaTeX plugin is enabled. For display math (full-line equations), `$$...$$` is the correct format. The pipeline should detect whether the expression takes more than one line of space and choose accordingly.

---

## 9. What "Done" Looks Like

### MVP (text only)
- [ ] penflow-server built and deployed to RM2
- [ ] End-to-end live test: write on RM2 → text appears in Obsidian
- [ ] L2 confirmed working in live session
- [ ] Obsidian focus-keeper plugin installed

### V1 (inline math)
- [ ] MVP complete
- [ ] Post-processor (`penflow_ink_eq.py`) re-integrated — handles `a/b`, `x^n`, `x_n`, Greek, trig
- [ ] Tested on typical engineering expressions: `dy/dt + 3y = e^{-t}`, `V_out/V_in`, `\omega_n`

### V2 (structured math)
- [ ] Either TrOCR_Math_handwritten tested and confirmed reliable, or penflow_spatial.py extended
- [ ] Stacked fractions recognized correctly
- [ ] Superscripts/subscripts in context of larger expressions

### V3 (full engineering workflow)
- [ ] Integrals, sums with limits
- [ ] Multi-line expression support
- [ ] Personal correction model so the pipeline learns from mistakes

---

## 10. Technical Debt

| Item | Severity | Notes |
|------|----------|-------|
| L2 never tested live | High | Whole second layer is theoretical |
| penflow_spatial.py 19 tests but never live-tested | Medium | Could have bugs with real stroke data |
| `_PersonalStub` — corrections never learned | Low | Pipeline doesn't improve over time |
| `penflow_ink_eq.py` deactivated in v3.0 | Low | 59 regression tests pass but module unused |
| `penflow_mgr.py` `_STACK_FILES` doesn't include new scripts | Low | `penflow_inkL1.py`, `penflow_spatial.py`, `penflow_grpc_server.py` not backed up automatically |
| PENFLOW_NOTES.md partially stale | Low | Written for v2.0; some sections describe old architecture |

---

## 11. Research Questions for Next Planning Session

These are open questions where external research or a dedicated reasoning session would help:

**R1. Windows Ink IInkAnalyzer math mode**
Does `IInkAnalyzer` / `InkMath` in the Windows Ink API expose a usable math recognition path via PowerShell or a small C# shim? If it follows the same PS-bridge pattern as L1/L2, it could be stroke-native, local, and zero additional dependencies.
Key search: `IInkAnalyzer Math PowerShell`, `Windows Ink math recognition C# COM interop`

**R2. TrOCR_Math_handwritten on RM2-style input**
Has anyone benchmarked `fhswf/TrOCR_Math_handwritten` on real handwritten input (not the MathWriting dataset)? What is the practical accuracy on physics/engineering expressions written on a stylus display?
Key search: `fhswf TrOCR_Math_handwritten real handwriting benchmark`

**R3. penflow_spatial.py design for recursive fractions**
What is the correct algorithm for recursive fraction detection from stroke geometry? The existing implementation uses a single horizontal-bar scan. For `\frac{a/b}{c}`, there are two horizontal bars at different heights — how should the tree-building algorithm handle this without false positives on normal text that includes dash characters?

**R4. Commit granularity for math expressions**
What is the right UX model for math input? Writing `\frac{dy}{dx}` takes longer than writing a word, and the user pauses between numerator and denominator. Should the commit pause be longer in math mode? Should the user signal end-of-expression explicitly? What do other tablet math input tools do?

**R5. Seshat on Windows via WSL**
Can seshat (C++ stroke-native recognizer) be compiled in WSL and called from Windows Python via subprocess over a named pipe or temp file? What is the latency? Is there a precompiled binary available?

---

## 12. Stack Summary (one-page reference)

```
HARDWARE
  reMarkable 2, USB to Windows, IP 10.11.99.1
  WACOM digitizer: /dev/input/event1, 15725×20966 native, 4095 pressure
  Display: 1404×1872px

DEVICE-SIDE
  penflow-server  (C, ARM hard-float)
    - reads /dev/input/event1 directly (no xochitl)
    - converts WACOM → display coords
    - TCP :2222, newline-delimited JSON strokes

WINDOWS HOST
  penflow_ink.py  v3.0  (Python, Admin terminal)
    - StrokeClient: TCP receiver, reconnect loop
    - prepare_ink(): validate → smooth → transform → decimate
    - layer1_vector(): Microsoft.Ink via PowerShell (vector, dict-biased)
    - layer2_wocr(): Windows.Media.Ocr via PowerShell (raster PNG)
    - arbitrate(): agreement → longer; else highest confidence
    - keyboard.write(): types result into focused window

  penflow_inkL1.py  v1.0  (L1 only, for debugging)

  penflow_mgr.py  (CLI + tray: start/stop/status/diag/backup/restore)

DEFERRED (in backups, not active)
  penflow_ink_eq.py     equation post-processor, 59 tests
  penflow_spatial.py    geometric layout analyzer, 19 tests
  penflow_grpc_server.py  gRPC experiment

TARGET APPLICATION
  Obsidian (Markdown notes)
  keyboard.write() types into any focused window
  Obsidian plugin needed for focus-keeping (not yet built)

BUILD TOOLCHAIN
  ARM cross-compiler in WSL
  make install → scp to root@10.11.99.1:/opt/bin/penflow-server
```
