# penflow — Handoff Prompt for Planning Session

## What is this project?

**rm2elxnk** is a reMarkable 2 toolkit. It has four components:

| Component | Status | What it does |
| --- | --- | --- |
| `lamp` | Done | On-device app: pen/gesture/text input driver |
| `genie` | Done | On-device app: gesture→command dispatcher |
| `iago` | Done | On-device app: shape/annotation UI |
| `penflow` | In progress | Stream tablet strokes over TCP → recognize as text → type into Windows |

## penflow pipeline (what exists and works)

```
reMarkable 2 (ARM)                    Windows host
┌─────────────────────┐               ┌──────────────────────────────┐
│  penflow-server-raw │──TCP:2222 ──▶│  penflow_ink.py              │
│  (C, /dev/input)    │  JSON lines   │  • StrokeClient receives pts │
│  streams every      │               │  • groups into strokes       │
│  SYN_REPORT as      │               │  • smooth_stroke() Gaussian  │
│  {type,x,y,p}       │               │  • after 1.8s silence:       │
└─────────────────────┘               │    → PowerShell subprocess   │
                                      │    → InkRecognizerContainer  │
                                      │    → keyboard.write(text)    │
                                      └──────────────────────────────┘
```

**Confirmed working:**
- `penflow-server-raw` streams raw WACOM events correctly
- `penflow_viz.py` displays strokes correctly (rot=180, mirror_y=True)
- `StrokeClient` / `penflow_client.py` receives and parses events
- PowerShell subprocess launches, loads WinRT types, runs `InkRecognizerContainer`
- `keyboard.write()` types into focused window

## The problem: recognition quality is very poor

Recognition *runs* but output is garbage. Example — user wrote "Hello":

```
[ink] recognizing  2 stroke(s)  714 pts
[ink] recognized: "! . I 1 '"
```

```
[ink] recognizing  1 stroke(s)  368 pts
[ink] recognized: '. - .. ., ./'
```

The recognizer returns punctuation/symbols, not letters.

## Root causes identified (unconfirmed, need investigation)

1. **Coordinate system may be wrong for the recognizer.**
   - RM2 raw WACOM coords: 0–15725 (x), 0–20966 (y) in hardware space
   - After conversion to display pixels: 0–1403 (x), 0–1871 (y)
   - After `ROTATION=180 + MIRROR_Y=True` transform: coords are flipped
   - `INK_SCALE = 96/226 ≈ 0.425` applied to scale to screen DPI
   - **Unknown:** does the recognizer need a specific coordinate range / origin?
   - **Unknown:** is the orientation (top-left origin, Y-down) correct for InkStroke?

2. **Raw point density is very high.**
   - 714 pts in 2 strokes for one word = ~357 pts/stroke
   - The Gaussian smoother reduces noise but does not reduce point count
   - Dense overlapping points may confuse the stroke geometry model

3. **`InkRecognizerContainer` may need `InkDrawingAttributes` set.**
   - `InkStrokeBuilder.CreateStroke()` builds geometry but the stroke has no
     drawing attributes (pen tip size, color). The recognizer may use tip size
     to infer letter scale. Default tip may be 1×1 which mismatches the coords.
   - `InkStrokeBuilder.SetDefaultDrawingAttributes()` should be called before
     `CreateStroke()` with a size matching the expected writing scale.

4. **Word segmentation is splitting one word into many segments.**
   - Each `InkRecognitionResult` = one recognized "word segment"
   - Getting 5+ segments for a single written word means the engine is seeing
     individual strokes as separate words rather than one word
   - Cause: possibly wrong coordinate scale, or missing `InkRecognitionScope`

5. **Alternative: `InkRecognizerContainer` is deprecated / unreliable on Win11.**
   - The WinRT `Windows.UI.Input.Inking` namespace is a UWP API
   - On Windows 11 it may be poorly supported outside a UWP app context
   - Alternative engines to consider:
     a. **Windows.Media.Ocr** on a rendered stroke image (PIL → bitmap → OCR)
     b. **Microsoft.Ink** (legacy COM Tablet PC API, works in Win32/PS without UWP)
     c. **Azure AI Vision handwriting** (cloud, no install required)
     d. **Tesseract** on rendered stroke image
     e. **Google Cloud Vision** (cloud)

## Files

```
rm2elxnk/
  src/penflow/
    host/
      penflow_ink.py          ← main file being worked on
      penflow_viz.py          ← working visualizer (reference for coords)
      penflow_client.py       ← TCP client, StrokeClient class
      penflow_viz_working.py  ← backup of confirmed working viz
    server/
      penflow_server.c        ← stroke-mode server (pen up/down events)
      penflow_server_raw.c    ← raw-mode server (every SYN_REPORT)
    README.md
  ROADMAP.md
  README.md
```

## Key coordinate facts

- **WACOM hardware → display pixels:**
  - `disp_x = wacom_x * 1404 / 15725`
  - `disp_y = 1872 - (wacom_y * 1872 / 20966)`
- **penflow-server-raw emits display-pixel coords** (conversion done on device)
- **Working orientation:** `ROTATION=180, MIRROR_X=False, MIRROR_Y=True`
  (device held landscape, power button bottom-left)
- **Display resolution:** 1404 × 1872 px at 226 DPI

## What needs to be planned

1. **Diagnose** whether `InkRecognizerContainer` is the right API at all on this setup.
   - Need a minimal test: hardcode a known "Hello" stroke geometry (e.g. from
     a reference source) and verify the PS script returns "Hello" before adding
     the RM2 data pipeline.

2. **If InkRecognizerContainer works with synthetic data:**
   - Fix the coordinate/attribute pipeline to match what it expects
   - Identify correct `InkDrawingAttributes` size for the coord scale used

3. **If InkRecognizerContainer does not work reliably:**
   - Evaluate `Microsoft.Ink` (legacy Tablet PC COM API — `Microsoft.Ink.dll`,
     ships with Windows, works in PowerShell without UWP context)
   - Evaluate render-to-image → OCR as fallback (simpler, more debuggable)

4. **Point decimation before recognition:**
   - At 714 pts/word the input is oversampled; downsample to ~50–100 pts/stroke
   - Ramer-Douglas-Peucker or simple stride decimation

## Goal

User writes words on the reMarkable 2 tablet in normal handwriting.
After a ~1.5–2s pause, the recognized text appears typed in the currently
focused Windows application (Notepad, browser, VS Code, etc.).
One word or short phrase per writing burst. No buttons needed.
