#!/usr/bin/env python3
"""
penflow_ink.py — reMarkable 2 handwriting → Windows text typing

Recognition pipeline (hybrid vector + OCR):
  1. penflow-server-raw streams raw WACOM events over TCP as JSON lines
  2. p=0 events split the stream into per-letter strokes
  3. After COMMIT_PAUSE silence, two passes run in parallel:
     A. OCR pass   — render all strokes to a single PNG → Windows.Media.Ocr
     B. Vector pass — stroke geometry features → Microsoft.Ink.RecognizerContext
  4. Results are merged: OCR is primary, vector fills in where OCR is empty/short
  5. keyboard.write() types the merged result into the focused window

Orientation confirmed by visual render inspection:
  Portrait, power button top-left → INK_ROTATION=270, MIRROR_Y=True

Usage:
    python penflow_ink.py                   # 10.11.99.1:2222
    python penflow_ink.py 192.168.1.50
    python penflow_ink.py 10.11.99.1 2222

NOTE: Run under Windows Python (not WSL).
"""

import sys, os, threading, time, subprocess, json, math, tempfile, textwrap

from penflow_client  import StrokeClient
import penflow_personal as personal

# ── connection ─────────────────────────────────────────────────────────────────
HOST = sys.argv[1] if len(sys.argv) > 1 else "10.11.99.1"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 2222

# ── ink orientation (confirmed from visual render inspection) ──────────────────
# Portrait hold, power button top-left.
# r270_mx0_my1.png = readable "Hello" — confirmed correct.
INK_ROTATION = 270
INK_MIRROR_X = False
INK_MIRROR_Y = True

# ── timing ─────────────────────────────────────────────────────────────────────
COMMIT_PAUSE = 1.8    # seconds silence → recognition fires
STROKE_GAP   = 0.20   # time-gap fallback for stroke splitting
MIN_POINT_P  = 200    # discard hover/proximity noise; RM2 range 0–4095

# ── render settings ────────────────────────────────────────────────────────────
# RENDER_H: target image height in pixels.
# OCR confirmed working at 512px. Larger = slower PS startup, better accuracy.
RENDER_H       = 512
# Padding expressed as fraction of letter height (not image height).
# Keeps letters large relative to canvas regardless of word length.
RENDER_PAD_REL = 0.5    # 50% of letter height on each side

# ── coordinate space ───────────────────────────────────────────────────────────
RM_W, RM_H = 1404, 1872
P_MAX       = 4095

# ── pressure-weighted Gaussian smoother ────────────────────────────────────────
_SMOOTH_WIN  = 5
_SMOOTH_HALF = _SMOOTH_WIN // 2
_GAUSS = [math.exp(-0.5 * ((i - _SMOOTH_HALF) / (_SMOOTH_HALF / 2 + 0.001)) ** 2)
          for i in range(_SMOOTH_WIN)]


def smooth_stroke(pts):
    """Pressure-weighted Gaussian smoothing on (x, y, p) list."""
    n = len(pts)
    if n < _SMOOTH_WIN:
        return pts
    out = []
    for i in range(n):
        wx = wy = wsum = 0.0
        for j in range(_SMOOTH_WIN):
            k = i + j - _SMOOTH_HALF
            if k < 0 or k >= n:
                continue
            pp  = pts[k][2]
            w   = _GAUSS[j] * (pp / P_MAX + 0.1)
            wx   += w * pts[k][0]
            wy   += w * pts[k][1]
            wsum += w
        out.append((wx / wsum, wy / wsum, pts[i][2]))
    return out


def _ink_transform(x, y):
    """RM2 display-space → render-space (rot=270, mirror_y=True)."""
    rx, ry, rw, rh = RM_H - 1 - y,  x,  RM_H,  RM_W
    ry = rh - 1 - ry   # mirror_y
    return float(rx), float(ry)


def _prepare_ink(strokes):
    """
    Smooth, transform, decimate strokes.
    Returns list of xy-only point lists in render-space, or [] if nothing usable.
    """
    ink = []
    for pts in strokes:
        pts  = smooth_stroke(list(pts))
        xys  = [_ink_transform(p[0], p[1]) for p in pts]
        dec  = [xys[0]] if xys else []
        for pt in xys[1:]:
            dx = pt[0] - dec[-1][0];  dy = pt[1] - dec[-1][1]
            if dx*dx + dy*dy >= 4:
                dec.append(pt)
        if len(dec) >= 2:
            ink.append(dec)
    return ink


# ── render ─────────────────────────────────────────────────────────────────────

def render_to_file(ink, path):
    """
    Render pre-prepared ink (list of xy lists) to a PNG at RENDER_H px tall.
    Padding is proportional to letter height so single letters aren't dwarfed.
    Returns False if nothing to render.
    """
    from PIL import Image, ImageDraw

    if not ink:
        return False

    all_xs = [p[0] for s in ink for p in s]
    all_ys = [p[1] for s in ink for p in s]
    x0, y0 = min(all_xs), min(all_ys)
    w  = max(all_xs) - x0
    h  = max(all_ys) - y0

    scale  = RENDER_H / max(h, 1)
    pad    = int(h * scale * RENDER_PAD_REL)   # relative to letter height
    lw     = max(2, int(RENDER_H / 40))

    img_w  = int(w * scale) + pad * 2
    img_h  = int(h * scale) + pad * 2

    img    = Image.new("RGB", (img_w, img_h), "white")
    draw   = ImageDraw.Draw(img)

    for stroke in ink:
        pts = [(int((p[0] - x0) * scale) + pad,
                int((p[1] - y0) * scale) + pad) for p in stroke]
        draw.line(pts, fill="black", width=lw)

    img.save(path)
    return True


# ── PowerShell script: dual OCR + vector in one subprocess call ────────────────
#
# Runs both Windows.Media.Ocr (image) and Microsoft.Ink.RecognizerContext
# (vector) in a single PS process — avoids two cold-start overheads.
# Returns JSON: {"ocr":"...", "vec":"..."}

_PS_DUAL_BODY = textwrap.dedent(r"""
    param([string]$ImagePath, [string]$StrokesJson)

    Add-Type -AssemblyName System.Runtime.WindowsRuntime
    Add-Type -AssemblyName System.Drawing
    Add-Type -Path 'C:\Program Files\Common Files\microsoft shared\ink\Microsoft.Ink.dll'
    [void][Windows.Media.Ocr.OcrEngine,           Windows.Foundation, ContentType=WindowsRuntime]
    [void][Windows.Graphics.Imaging.BitmapDecoder, Windows.Foundation, ContentType=WindowsRuntime]
    [void][Windows.Storage.StorageFile,            Windows.Foundation, ContentType=WindowsRuntime]

    $aw = ([System.WindowsRuntimeSystemExtensions].GetMethods() |
        Where-Object { $_.Name -eq 'AsTask' -and
            $_.GetParameters().Count -eq 1 -and
            $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
    function AW($op, $t) {
        $task = $aw.MakeGenericMethod($t).Invoke($null, @($op))
        $task.Wait(-1) | Out-Null
        $task.Result
    }

    # ── OCR pass ──────────────────────────────────────────────────────────────
    $ocrText = ''
    try {
        $engine = [Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages()
        if ($engine) {
            $file   = AW ([Windows.Storage.StorageFile]::GetFileFromPathAsync($ImagePath)) `
                         ([Windows.Storage.StorageFile])
            $stream = AW ($file.OpenAsync([Windows.Storage.FileAccessMode]::Read)) `
                         ([Windows.Storage.Streams.IRandomAccessStream])
            $dec    = AW ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($stream)) `
                         ([Windows.Graphics.Imaging.BitmapDecoder])
            $bmp    = AW ($dec.GetSoftwareBitmapAsync()) `
                         ([Windows.Graphics.Imaging.SoftwareBitmap])
            $result = AW ($engine.RecognizeAsync($bmp)) ([Windows.Media.Ocr.OcrResult])
            $ocrText = $result.Text.Trim()
        }
    } catch { $ocrText = '' }

    # ── Vector pass (Microsoft.Ink) ────────────────────────────────────────────
    $vecText = ''
    try {
        $allStrokes = ConvertFrom-Json $StrokesJson
        $ink = New-Object Microsoft.Ink.Ink
        foreach ($s in $allStrokes) {
            if ($s.Count -lt 2) { continue }
            $pts = New-Object 'System.Drawing.Point[]' $s.Count
            for ($i = 0; $i -lt $s.Count; $i++) {
                $pts[$i] = New-Object System.Drawing.Point([int]$s[$i][0], [int]$s[$i][1])
            }
            $ink.CreateStroke($pts) | Out-Null
        }
        if ($ink.Strokes.Count -gt 0) {
            $recognizers = New-Object Microsoft.Ink.Recognizers
            # prefer English US
            $recog = $null
            for ($i = 0; $i -lt $recognizers.Count; $i++) {
                if ($recognizers[$i].Name -match 'English \(US\)') { $recog = $recognizers[$i]; break }
            }
            if (-not $recog) { $recog = $recognizers[0] }
            $rc = $recog.CreateRecognizerContext()
            $rc.Strokes = $ink.Strokes
            $status = [Microsoft.Ink.RecognitionStatus]::NoError
            $res = $rc.Recognize([ref]$status)
            if ($status -eq [Microsoft.Ink.RecognitionStatus]::NoError) {
                $vecText = $res.TopString.Trim()
            }
        }
    } catch { $vecText = '' }

    # ── emit JSON result ──────────────────────────────────────────────────────
    $ocrEsc = $ocrText -replace '"', '\"'
    $vecEsc = $vecText -replace '"', '\"'
    Write-Output "{`"ocr`":`"$ocrEsc`",`"vec`":`"$vecEsc`"}"
""").strip()

_ps_dual_path = os.path.join(tempfile.gettempdir(), "penflow_ink_dual.ps1")
with open(_ps_dual_path, "w", encoding="utf-8") as _f:
    _f.write(_PS_DUAL_BODY)

_PS_EXE = r"C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe"
if not os.path.exists(_PS_EXE):
    _PS_EXE = "powershell.exe"


# ── stroke geometry features ───────────────────────────────────────────────────

def _stroke_features(ink):
    """
    Compute simple geometry features from pre-prepared ink.
    Returns a dict of features for post-merge disambiguation.
    """
    if not ink:
        return {}

    all_xs = [p[0] for s in ink for p in s]
    all_ys = [p[1] for s in ink for p in s]
    w = max(all_xs) - min(all_xs)
    h = max(all_ys) - min(all_ys)

    features = {
        "n_strokes":  len(ink),
        "aspect":     w / max(h, 1),       # >1 = wide, <0.3 = very narrow (l, i, 1)
        "total_pts":  sum(len(s) for s in ink),
    }

    # Per-stroke: classify vertical (|) vs curved (e, o, c) vs diagonal (/)
    stroke_types = []
    for s in ink:
        xs = [p[0] for p in s]; ys = [p[1] for p in s]
        sw = max(xs) - min(xs);  sh = max(ys) - min(ys)
        if sw < sh * 0.15:
            stroke_types.append("vertical")
        elif sh < sw * 0.15:
            stroke_types.append("horizontal")
        else:
            stroke_types.append("curved")
    features["stroke_types"] = stroke_types

    return features


def _merge_results(ocr, vec, features):
    """
    Merge OCR and vector results using stroke geometry as a tiebreaker.

    Rules (in priority order):
    1. If OCR result is non-empty and length matches stroke count → use OCR
    2. If OCR result is non-empty but suspiciously long/short → consider vector
    3. If only one pass returned something → use that
    4. Prefer longer result (more complete recognition)
    """
    ocr = (ocr or "").strip()
    vec = (vec or "").strip()
    n   = features.get("n_strokes", 1)

    print(f"[ink]   ocr={ocr!r}  vec={vec!r}  strokes={n}  "
          f"aspect={features.get('aspect',0):.2f}  "
          f"types={features.get('stroke_types','?')}")

    # Both empty
    if not ocr and not vec:
        return ""

    # Only one has a result
    if ocr and not vec:
        return ocr
    if vec and not ocr:
        return vec

    # Both have results — use geometry to pick
    # OCR length vs stroke count heuristic:
    # For single letters: OCR should return 1 char. If it returns >2, it hallucinated.
    if n == 1:
        if len(ocr) == 1:
            return ocr          # clean single-letter OCR
        if len(vec) == 1:
            return vec          # vector got a clean single letter, OCR over-read
        # both multi-char: take shorter (less hallucination)
        return ocr if len(ocr) <= len(vec) else vec

    # Multi-stroke word: OCR is primary, vector as sanity check
    # If OCR result length is wildly different from stroke count, down-weight it
    ocr_ratio = len(ocr) / max(n, 1)
    if 0.5 <= ocr_ratio <= 2.5:
        return ocr              # OCR length plausible for stroke count
    if len(vec) > 0:
        return vec              # vector more plausible
    return ocr                  # fall back to OCR anyway


# ── main recognition ───────────────────────────────────────────────────────────

def recognize_strokes(strokes):
    """
    strokes: list of (x,y,p) lists in RM2 display-space.
    Returns recognized string, or '' on failure.
    """
    ink = _prepare_ink(strokes)
    if not ink:
        print("[ink] no renderable strokes")
        return ""

    features = _stroke_features(ink)

    # Write image to temp file
    fd, img_path = tempfile.mkstemp(suffix=".png", prefix="penflow_render_")
    os.close(fd)

    # Build stroke JSON for vector pass (integer coords, decimated)
    strokes_json = json.dumps([[list(map(int, p)) for p in s] for s in ink])

    try:
        if not render_to_file(ink, img_path):
            return ""

        r = subprocess.run(
            [_PS_EXE, "-NoProfile", "-NonInteractive",
             "-ExecutionPolicy", "Bypass",
             "-File", _ps_dual_path,
             img_path,
             strokes_json],
            capture_output=True, text=True, timeout=25,
        )
    finally:
        if os.path.exists(img_path):
            os.unlink(img_path)

    if r.returncode != 0:
        stderr = r.stderr.strip()
        print(f"[ink] PS error ({r.returncode}): {stderr[:300]}")
        return ""

    # Parse JSON output
    stdout = r.stdout.strip()
    # Find the last JSON object (PS may emit other lines before it)
    ocr_text = vec_text = ""
    for line in reversed(stdout.splitlines()):
        line = line.strip()
        if line.startswith("{") and line.endswith("}"):
            try:
                data = json.loads(line)
                ocr_text = data.get("ocr", "")
                vec_text = data.get("vec", "")
                break
            except json.JSONDecodeError:
                continue

    merged = _merge_results(ocr_text, vec_text, features)

    # ── personal model: override + log ────────────────────────────────────────
    fkey   = personal.feature_key(features)
    final  = personal.apply_personal(fkey, ocr_text, vec_text, merged)
    personal.record_event(features, ocr_text, vec_text, final, ink)

    return final


# ── type into focused window ───────────────────────────────────────────────────

def type_text(text):
    try:
        import keyboard
        keyboard.write(text + " ", delay=0.008)
        return True
    except ImportError:
        print("[ink] 'keyboard' not installed — run: pip install keyboard")
        return False
    except Exception as e:
        print(f"[ink] keyboard.write error: {e}")
        print("[ink]   → try running the terminal as Administrator")
        return False


# ── shared stroke buffer ───────────────────────────────────────────────────────

_lock          = threading.Lock()
_cur_stroke    = []
_strokes_ready = []
_last_pt_time  = 0.0


# ── commit worker ──────────────────────────────────────────────────────────────

def _commit_worker():
    while True:
        time.sleep(0.05)
        now = time.monotonic()

        with _lock:
            # time-gap fallback flush
            if _cur_stroke and (now - _last_pt_time) >= STROKE_GAP:
                _strokes_ready.append(list(_cur_stroke))
                _cur_stroke.clear()

            if not _strokes_ready or (now - _last_pt_time) < COMMIT_PAUSE:
                continue

            strokes = list(_strokes_ready)
            _strokes_ready.clear()

        total = sum(len(s) for s in strokes)
        print(f"[ink] recognizing  {len(strokes)} stroke(s)  {total} pts …")

        text = recognize_strokes(strokes)

        if text:
            print(f"[ink] recognized: {text!r}")
            if type_text(text):
                print("[ink] typed OK")
                personal.confirm_last()
        else:
            print("[ink] no result — nothing typed")


# ── network thread ─────────────────────────────────────────────────────────────

def _net_thread():
    global _last_pt_time

    def on_connect():
        print(f"[ink] connected to {HOST}:{PORT}")

    def on_disconnect():
        print("[ink] disconnected — reconnecting…")

    for ev in StrokeClient(HOST, PORT).events_forever(
            on_connect=on_connect, on_disconnect=on_disconnect):

        t   = ev.get("type")
        now = time.monotonic()

        if t == "raw":
            x, y, p = ev["x"], ev["y"], ev["p"]
            with _lock:
                if p == 0:
                    # explicit pen lift → end current stroke
                    if _cur_stroke:
                        _strokes_ready.append(list(_cur_stroke))
                        _cur_stroke.clear()
                elif p >= MIN_POINT_P:
                    _cur_stroke.append((x, y, p))
                    _last_pt_time = now

        elif t == "stroke":
            pts = ev.get("pts", [])
            if len(pts) >= 2:
                with _lock:
                    _strokes_ready.append([(p[0], p[1], p[2]) for p in pts])
                    _last_pt_time = now


# ── main ───────────────────────────────────────────────────────────────────────

def _correction_listener():
    """
    Listen for correction hotkey: Ctrl+Shift+Z
    When triggered, prompt user to type what they actually wrote.
    The correction is logged and the personal model is updated immediately.
    """
    try:
        import keyboard as kb
        def on_correct():
            print("\n[personal] correction mode — type the correct text and press Enter:")
            correct = input().strip()
            if correct:
                personal.correct_last(correct)
        kb.add_hotkey("ctrl+shift+z", on_correct)
    except Exception:
        pass   # keyboard not available or no admin rights — silent


def main():
    personal.load()

    print(f"[ink] penflow ink  {HOST}:{PORT}")
    print(f"[ink] ink rot={INK_ROTATION}  mirror_x={INK_MIRROR_X}  mirror_y={INK_MIRROR_Y}")
    print(f"[ink] commit after {COMMIT_PAUSE}s silence")
    print(f"[ink] hybrid: render {RENDER_H}px → Windows.Media.Ocr  +  Microsoft.Ink vector")
    print(f"[ink] personal model: {personal.MODEL_FILE}")
    print(f"[ink] corrections log: {personal.CORRECTIONS_FILE}")
    print(f"[ink] Ctrl+Shift+Z to correct last result  |  Ctrl+C to quit\n")

    threading.Thread(target=_net_thread,       daemon=True).start()
    threading.Thread(target=_commit_worker,    daemon=True).start()
    threading.Thread(target=_correction_listener, daemon=True).start()

    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        print("\n[ink] quit")
        personal.analyze_habits()


if __name__ == "__main__":
    main()
