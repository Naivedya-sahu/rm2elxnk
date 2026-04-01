#!/usr/bin/env python3
"""
penflow_ink.py  v4.0  — reMarkable 2 → Windows handwriting recognition
Pipeline: RM2 strokes → L1 Microsoft.Ink + L2 Windows.Media.Ocr → keyboard.write()

USAGE (launched by external program)
  python penflow_ink.py [host] [port]
  env: PENFLOW_HOST, PENFLOW_PORT, PENFLOW_COMMIT_PAUSE, PENFLOW_HOTKEY

STDIN COMMANDS (from controlling plugin/process)
  pause   — suspend recognition (buffer strokes)
  resume  — resume recognition
  quit    — clean shutdown
  status  — print current state to stdout

DEPENDENCIES
  pip install pillow keyboard
"""

import sys, os, re, threading, time, subprocess, json, math, tempfile, socket
from concurrent.futures import ThreadPoolExecutor
from PIL import Image as _PilImage, ImageDraw as _PilDraw

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if hasattr(sys.stderr, "reconfigure"):
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

# ── Config (env vars override argv, argv overrides defaults) ──────────
HOST         = os.environ.get("PENFLOW_HOST") or (sys.argv[1] if len(sys.argv) > 1 else "10.11.99.1")
PORT         = int(os.environ.get("PENFLOW_PORT") or (sys.argv[2] if len(sys.argv) > 2 else 2222))
COMMIT_PAUSE = float(os.environ.get("PENFLOW_COMMIT_PAUSE", "1.8"))
STROKE_GAP   = 0.20
MIN_POINT_P  = 200
PAUSE_HOTKEY = os.environ.get("PENFLOW_HOTKEY", "ctrl+shift+p")

# ── Coordinate / render constants ─────────────────────────────────────
RM_W, RM_H     = 1404, 1872
P_MAX          = 4095
INK_ROTATION   = 90
INK_MIRROR_Y   = True
INK_MIRROR_X   = False
RENDER_OCR_H   = 512
RENDER_OCR_SW  = 4
RENDER_OCR_PAD = 0.4

# ── PowerShell ────────────────────────────────────────────────────────
_PS_EXE = r"C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe"
if not os.path.exists(_PS_EXE):
    _PS_EXE = "powershell.exe"

# Write PS scripts to a per-process temp dir (keeps host/ clean)
_TMP_DIR   = tempfile.mkdtemp(prefix="penflow_")
_PS_L1     = os.path.join(_TMP_DIR, "l1_vec.ps1")
_PS_L2     = os.path.join(_TMP_DIR, "l2_ocr.ps1")

# ── Pause state ───────────────────────────────────────────────────────
_active = threading.Event()
_active.set()

def _is_paused():  return not _active.is_set()
def _pause():      _active.clear();  print("STATUS paused",  flush=True)
def _resume():     _active.set();    print("STATUS resumed", flush=True)


# ═════════════════════════════════════════════════════════════════════
# TCP CLIENT
# ═════════════════════════════════════════════════════════════════════

class StrokeClient:
    def __init__(self, host, port):
        self.host = host; self.port = port
        self._sock = None; self._file = None

    def connect(self):
        self._sock = socket.create_connection((self.host, self.port))
        self._sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._file = self._sock.makefile("r")

    def disconnect(self):
        if self._sock:
            try: self._sock.close()
            except OSError: pass
        self._sock = None; self._file = None

    def events(self):
        if self._file is None: raise ConnectionError("not connected")
        for line in self._file:
            line = line.strip()
            if line: yield json.loads(line)
        raise ConnectionError("server closed connection")

    def events_forever(self, on_connect=None, on_disconnect=None):
        while True:
            try:
                self.connect()
                if on_connect: on_connect()
                yield from self.events()
            except (ConnectionError, OSError, json.JSONDecodeError) as e:
                print(f"NET disconnected: {e}", file=sys.stderr)
                self.disconnect()
                if on_disconnect: on_disconnect()
                time.sleep(2.0)


# ═════════════════════════════════════════════════════════════════════
# STROKE PROCESSING
# ═════════════════════════════════════════════════════════════════════

_SMOOTH_WIN  = 5
_SMOOTH_HALF = _SMOOTH_WIN // 2
_GAUSS_W     = [math.exp(-0.5 * ((i - _SMOOTH_HALF) / (_SMOOTH_HALF / 2 + 0.001)) ** 2)
                for i in range(_SMOOTH_WIN)]


def _smooth(pts):
    n = len(pts)
    if n < _SMOOTH_WIN: return pts
    out = []
    for i in range(n):
        wx = wy = wsum = 0.0
        for j in range(_SMOOTH_WIN):
            k = i + j - _SMOOTH_HALF
            if 0 <= k < n:
                w = _GAUSS_W[j] * (pts[k][2] / P_MAX + 0.1)
                wx += w * pts[k][0]; wy += w * pts[k][1]; wsum += w
        out.append((wx / wsum, wy / wsum, pts[i][2]))
    return out


def _transform(x, y):
    rx, ry = float(RM_H - 1 - y), float(x)
    rh     = float(RM_W)
    if INK_MIRROR_Y: ry = rh - 1.0 - ry
    if INK_MIRROR_X: rx = float(RM_H) - 1.0 - rx
    return rx, ry


def _decimate(xys, min_dist_sq=4.0):
    if not xys: return xys
    out = [xys[0]]
    for pt in xys[1:-1]:
        dx = pt[0] - out[-1][0]; dy = pt[1] - out[-1][1]
        if dx*dx + dy*dy >= min_dist_sq: out.append(pt)
    if len(xys) > 1: out.append(xys[-1])
    return out


def prepare_ink(raw_strokes):
    ink = []; ink_int = []
    for raw in raw_strokes:
        if not raw or max(p[2] for p in raw) < MIN_POINT_P: continue
        pts = [(min(max(p[0], 0), RM_W-1), min(max(p[1], 0), RM_H-1), p[2])
               for p in raw if p[2] >= MIN_POINT_P]
        if len(pts) < 2: continue
        xys = _decimate([_transform(p[0], p[1]) for p in _smooth(pts)])
        if len(xys) < 2: continue
        ink.append(xys)
        ink_int.append([(int(p[0]), int(p[1])) for p in xys])
    return ink, ink_int


# ═════════════════════════════════════════════════════════════════════
# RENDER
# ═════════════════════════════════════════════════════════════════════

def render_to_file(ink, path):
    if not ink: return False
    all_xs = [p[0] for s in ink for p in s]
    all_ys = [p[1] for s in ink for p in s]
    x0, y0 = min(all_xs), min(all_ys)
    w = max(all_xs) - x0; h = max(all_ys) - y0

    if h < w * 0.05 or h < 1:
        ink = [[(p[1], p[0]) for p in s] for s in ink]
        all_xs = [p[0] for s in ink for p in s]; all_ys = [p[1] for s in ink for p in s]
        x0, y0 = min(all_xs), min(all_ys); w = max(all_xs)-x0; h = max(all_ys)-y0
        if h < 1: return False

    scale = min(RENDER_OCR_H / h, (RENDER_OCR_H * 4) / max(w, 1))
    pad   = min(80, max(8, int(h * RENDER_OCR_PAD)))
    lw    = max(2, RENDER_OCR_SW)
    img   = _PilImage.new("RGB", (int(w*scale)+pad*2, int(h*scale)+pad*2), "white")
    draw  = _PilDraw.Draw(img)

    for stroke in ink:
        pts = [(int((p[0]-x0)*scale)+pad, int((p[1]-y0)*scale)+pad) for p in stroke]
        if len(pts) == 1:
            x, y = pts[0]; r = max(1, lw//2)
            draw.ellipse([x-r, y-r, x+r, y+r], fill="black")
        else:
            draw.line(pts, fill="black", width=lw)
    img.save(path)
    return True


# ═════════════════════════════════════════════════════════════════════
# LAYER 1 — Microsoft.Ink (PowerShell)
# ═════════════════════════════════════════════════════════════════════

_PS_L1_BODY = r"""param([string]$DataFile)
Add-Type -Path 'C:\Program Files\Common Files\microsoft shared\ink\Microsoft.Ink.dll'
Add-Type -AssemblyName System.Drawing
$result = @{ vec = ''; err = '' }
try {
    $raw = Get-Content -Raw -LiteralPath $DataFile | ConvertFrom-Json
    $ink = New-Object Microsoft.Ink.Ink
    foreach ($s in $raw) {
        if ($s.Count -lt 2) { continue }
        $pts = New-Object 'System.Drawing.Point[]' $s.Count
        for ($i = 0; $i -lt $s.Count; $i++) {
            $pts[$i] = [System.Drawing.Point]::new([int]$s[$i][0], [int]$s[$i][1])
        }
        $ink.CreateStroke($pts) | Out-Null
    }
    if ($ink.Strokes.Count -eq 0) { throw "no strokes" }
    $recognizers = New-Object Microsoft.Ink.Recognizers
    $recog = $null
    for ($i = 0; $i -lt $recognizers.Count; $i++) {
        if ($recognizers[$i].Name -match 'English') { $recog = $recognizers[$i]; break }
    }
    if (-not $recog) {
        if ($recognizers.Count -eq 0) { throw "no recognizers installed" }
        $recog = $recognizers[0]
    }
    $rc = $recog.CreateRecognizerContext()
    $rc.Strokes = $ink.Strokes
    $status = [Microsoft.Ink.RecognitionStatus]::NoError
    $res = $rc.Recognize([ref]$status)
    if ($status -eq [Microsoft.Ink.RecognitionStatus]::NoError) {
        $result.vec = $res.TopString.Trim()
    } else { $result.err = "status:$status" }
} catch { $result.err = $_.Exception.Message }
$v = ($result.vec -replace '\\','\\' -replace '"','\"' -replace "`r`n",'\n' -replace "`n",'\n' -replace "`r",'\n')
$e = ($result.err -replace '\\','\\' -replace '"','\"' -replace "`r`n",'\n' -replace "`n",'\n' -replace "`r",'\n')
Write-Output "{`"vec`":`"$v`",`"err`":`"$e`"}"
"""

with open(_PS_L1, "w", encoding="utf-8") as _f: _f.write(_PS_L1_BODY)


def layer1_vector(ink_int):
    if not ink_int: return ("", 0.0)
    fd, dp = tempfile.mkstemp(suffix=".json", dir=_TMP_DIR)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f: json.dump(ink_int, f)
        try:
            r = subprocess.run(
                [_PS_EXE, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                 "-File", _PS_L1, dp],
                capture_output=True, text=True, timeout=15)
        except subprocess.TimeoutExpired:
            return ("", 0.0)
    finally:
        try: os.unlink(dp)
        except OSError: pass

    if r.returncode != 0: return ("", 0.0)
    for line in reversed(r.stdout.strip().splitlines()):
        s = line.strip()
        if s.startswith("{") and s.endswith("}"):
            try:
                data = json.loads(s)
                t = data.get("vec", "").strip()
                return (t, 0.6 if t and any(c.isalnum() for c in t) else (0.3 if t else 0.0))
            except json.JSONDecodeError: pass
            break
    return ("", 0.0)


# ═════════════════════════════════════════════════════════════════════
# LAYER 2 — Windows.Media.Ocr (PowerShell)
# ═════════════════════════════════════════════════════════════════════

_PS_L2_BODY = r"""param([string]$ImagePath)
Add-Type -AssemblyName System.Runtime.WindowsRuntime
[void][Windows.Media.Ocr.OcrEngine,            Windows.Foundation, ContentType=WindowsRuntime]
[void][Windows.Graphics.Imaging.BitmapDecoder, Windows.Foundation, ContentType=WindowsRuntime]
[void][Windows.Graphics.Imaging.SoftwareBitmap,Windows.Foundation, ContentType=WindowsRuntime]
$awMethod = ([System.WindowsRuntimeSystemExtensions].GetMethods() |
    Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and
                   $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
function AW([object]$op,[type]$t) {
    $task = $awMethod.MakeGenericMethod($t).Invoke($null,@($op))
    if (-not $task.Wait(8000)) { throw "timeout:$($t.Name)" }
    if ($task.IsFaulted) { throw $task.Exception.InnerException }
    $task.Result
}
$result = @{ ocr = ''; err = ''; lines = 0 }
try {
    $mem     = [System.IO.MemoryStream]::new([System.IO.File]::ReadAllBytes($ImagePath))
    $ras     = [System.IO.WindowsRuntimeStreamExtensions]::AsRandomAccessStream($mem)
    $decoder = AW ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($ras)) ([Windows.Graphics.Imaging.BitmapDecoder])
    $swBmp   = AW ($decoder.GetSoftwareBitmapAsync()) ([Windows.Graphics.Imaging.SoftwareBitmap])
    $engine  = [Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages()
    if (-not $engine) { throw "no OCR engine" }
    $res          = AW ($engine.RecognizeAsync($swBmp)) ([Windows.Media.Ocr.OcrResult])
    $lines        = @($res.Lines)
    $result.ocr   = (($lines | ForEach-Object { $_.Text }) -join ' ').Trim()
    $result.lines = $lines.Count
} catch { $result.err = $_.Exception.Message }
$o = ($result.ocr -replace '\\','\\' -replace '"','\"' -replace "`r`n",'\n' -replace "`n",'\n' -replace "`r",'\n')
$e = ($result.err -replace '\\','\\' -replace '"','\"' -replace "`r`n",'\n' -replace "`n",'\n' -replace "`r",'\n')
Write-Output "{`"ocr`":`"$o`",`"lines`":$($result.lines),`"err`":`"$e`"}"
"""

with open(_PS_L2, "w", encoding="utf-8") as _f: _f.write(_PS_L2_BODY)


def layer2_wocr(img_path):
    if not os.path.exists(img_path): return ("", 0.0)
    try:
        r = subprocess.run(
            [_PS_EXE, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
             "-File", _PS_L2, img_path],
            capture_output=True, text=True, timeout=20)
    except subprocess.TimeoutExpired:
        return ("", 0.0)
    if r.returncode != 0: return ("", 0.0)
    for line in reversed(r.stdout.strip().splitlines()):
        s = line.strip()
        if s.startswith("{") and s.endswith("}"):
            try:
                t = json.loads(s).get("ocr", "").strip()
                return (t, 0.75 if t else 0.0)
            except json.JSONDecodeError: pass
            break
    return ("", 0.0)


# ═════════════════════════════════════════════════════════════════════
# ARBITRATION
# ═════════════════════════════════════════════════════════════════════

def _agree(a, b):
    a, b = a.strip().lower(), b.strip().lower()
    if not a or not b: return False
    if a == b: return True
    s, l = (a, b) if len(a) <= len(b) else (b, a)
    return s in l and len(s) >= len(l) * 0.8


def arbitrate(vec, ocr):
    vt, vc = vec; ot, oc = ocr
    if _agree(vt, ot):
        return vt if len(vt) >= len(ot) else ot
    candidates = [(t, c) for t, c in [(vt, vc), (ot, oc)] if t]
    if not candidates: return ""
    return max(candidates, key=lambda x: x[1])[0]


# ═════════════════════════════════════════════════════════════════════
# RECOGNITION
# ═════════════════════════════════════════════════════════════════════

def recognize_strokes(raw_strokes):
    ink, ink_int = prepare_ink(raw_strokes)
    if not ink: return ""

    fd, img_path = tempfile.mkstemp(suffix=".png", dir=_TMP_DIR)
    os.close(fd)
    try:
        if not render_to_file(ink, img_path): return ""
        with ThreadPoolExecutor(max_workers=2) as ex:
            f1 = ex.submit(layer1_vector, ink_int)
            f2 = ex.submit(layer2_wocr,  img_path)
            try: vec = f1.result(timeout=30)
            except Exception: vec = ("", 0.0)
            try: ocr = f2.result(timeout=30)
            except Exception: ocr = ("", 0.0)
    finally:
        try: os.unlink(img_path)
        except OSError: pass

    result = arbitrate(vec, ocr)
    if result:
        print(f"RESULT {result}", flush=True)
    return result


# ═════════════════════════════════════════════════════════════════════
# OUTPUT
# ═════════════════════════════════════════════════════════════════════

try:
    import keyboard as _keyboard
    _keyboard_ok = True
except ImportError:
    _keyboard = None; _keyboard_ok = False


def type_text(text):
    if not _keyboard_ok: return False
    try:
        _keyboard.write(text + " ", delay=0.008)
        return True
    except Exception:
        return False


# ═════════════════════════════════════════════════════════════════════
# STROKE BUFFER + COMMIT WORKER
# ═════════════════════════════════════════════════════════════════════

_lock          = threading.Lock()
_cur_stroke    = []
_strokes_ready = []
_last_pt_time  = 0.0


def _commit_worker():
    while True:
        time.sleep(0.05)
        with _lock:
            now = time.monotonic()
            if _cur_stroke and (now - _last_pt_time) >= STROKE_GAP:
                _strokes_ready.append(list(_cur_stroke))
                _cur_stroke.clear()
            if not _strokes_ready or (now - _last_pt_time) < COMMIT_PAUSE: continue
            if _is_paused(): continue
            strokes = list(_strokes_ready)
            _strokes_ready.clear()

        text = recognize_strokes(strokes)
        if text: type_text(text)




# ═════════════════════════════════════════════════════════════════════
# NETWORK THREAD
# ═════════════════════════════════════════════════════════════════════

def _net_thread():
    global _last_pt_time
    client = StrokeClient(HOST, PORT)

    for ev in client.events_forever(
            on_connect=lambda: print(f"NET connected {HOST}:{PORT}", flush=True),
            on_disconnect=lambda: print("NET disconnected", flush=True)):

        t   = ev.get("type")
        now = time.monotonic()

        if t == "raw":
            try: x, y, p = ev["x"], ev["y"], ev["p"]
            except KeyError: continue
            with _lock:
                if p == 0:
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


# ═════════════════════════════════════════════════════════════════════
# STDIN COMMAND HANDLER (for controlling plugin / parent process)
# ═════════════════════════════════════════════════════════════════════

_COMMANDS = {
    "pause":  _pause,
    "resume": _resume,
    "status": lambda: print(f"STATUS {'paused' if _is_paused() else 'active'}", flush=True),
}


def _stdin_thread():
    """Read commands from stdin. Parent process writes 'pause', 'resume', 'quit', 'status'."""
    try:
        for raw in sys.stdin:
            cmd = raw.strip().lower()
            if cmd == "quit":
                os._exit(0)
            fn = _COMMANDS.get(cmd)
            if fn: fn()
    except (OSError, EOFError):
        pass  # stdin closed by parent — stay alive, network thread keeps running


# ═════════════════════════════════════════════════════════════════════
# MAIN
# ═════════════════════════════════════════════════════════════════════

def main():
    print(f"READY host={HOST} port={PORT} pause={COMMIT_PAUSE}s", flush=True)

    if _keyboard_ok:
        try:
            _keyboard.add_hotkey(PAUSE_HOTKEY, lambda: (_pause() if not _is_paused() else _resume()))
        except Exception:
            pass

    threading.Thread(target=_stdin_thread,  daemon=True).start()
    threading.Thread(target=_net_thread,    daemon=True).start()
    threading.Thread(target=_commit_worker, daemon=True).start()

    try:
        while True: time.sleep(1)
    except KeyboardInterrupt:
        pass
    finally:
        import shutil
        try: shutil.rmtree(_TMP_DIR, ignore_errors=True)
        except Exception: pass


if __name__ == "__main__":
    main()
