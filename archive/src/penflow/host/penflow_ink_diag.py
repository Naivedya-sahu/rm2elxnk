#!/usr/bin/env python3
"""
penflow_ink_diag.py — diagnostic tool

Connects to penflow-server-raw, captures ONE commit (writing burst + 1.8s pause),
saves the raw stroke JSON to diag_strokes.json, then calls the recognizer and
prints full debug output.

Run: python penflow_ink_diag.py
Write something on the tablet, wait 2 seconds, then check diag_strokes.json
and the output.
"""

import sys, os, threading, time, json, subprocess, textwrap, tempfile, math

sys.path.insert(0, os.path.dirname(__file__))
from penflow_client import StrokeClient

HOST = sys.argv[1] if len(sys.argv) > 1 else "10.11.99.1"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 2222

ROTATION     = 180
MIRROR_X     = False
MIRROR_Y     = True
COMMIT_PAUSE = 1.8
STROKE_GAP   = 0.20
MIN_POINT_P  = 0     # capture ALL points including lift/hover for analysis
RM_W, RM_H   = 1404, 1872
P_MAX        = 4095

DIAG_FILE      = os.path.join(os.path.dirname(__file__), "diag_strokes.json")
DIAG_RAW_FILE  = os.path.join(os.path.dirname(__file__), "diag_raw_pressure.json")

# ── transform ──────────────────────────────────────────────────────────────────
def _transform(x, y):
    if ROTATION == 0:    rx, ry, rw, rh = x,        y,        RM_W, RM_H
    elif ROTATION == 90: rx, ry, rw, rh = RM_H-1-y, x,        RM_H, RM_W
    elif ROTATION == 180:rx, ry, rw, rh = RM_W-1-x, RM_H-1-y, RM_W, RM_H
    else:                rx, ry, rw, rh = y,         RM_W-1-x, RM_H, RM_W
    if MIRROR_X: rx = rw - 1 - rx
    if MIRROR_Y: ry = rh - 1 - ry
    return float(rx), float(ry)

# ── collect one burst ──────────────────────────────────────────────────────────
_lock         = threading.Lock()
_cur_stroke   = []
_ready        = []
_last_pt_time = 0.0
_committed    = threading.Event()
_committed_strokes = []
_all_raw      = []   # every raw point including hover, for pressure analysis

def _net_thread():
    global _last_pt_time
    def on_connect(): print(f"[diag] connected — write something on the tablet, then wait 2s")
    for ev in StrokeClient(HOST, PORT).events_forever(on_connect=on_connect):
        t   = ev.get("type")
        now = time.monotonic()
        if t == "raw":
            x, y, p = ev["x"], ev["y"], ev["p"]
            with _lock:
                _all_raw.append({"t": round(now, 4), "x": x, "y": y, "p": p})
            if p < MIN_POINT_P:
                continue
            with _lock:
                if _cur_stroke and (now - _last_pt_time) >= STROKE_GAP:
                    _ready.append(list(_cur_stroke))
                    _cur_stroke.clear()
                _cur_stroke.append((x, y, p))
                _last_pt_time = now
        elif t == "stroke":
            pts = ev.get("pts", [])
            if len(pts) >= 2:
                with _lock:
                    _ready.append([(p[0], p[1], p[2]) for p in pts])
                    _last_pt_time = now

def _commit_watcher():
    while not _committed.is_set():
        time.sleep(0.05)
        now = time.monotonic()
        with _lock:
            if _cur_stroke and (now - _last_pt_time) >= STROKE_GAP:
                _ready.append(list(_cur_stroke))
                _cur_stroke.clear()
            if _ready and (now - _last_pt_time) >= COMMIT_PAUSE:
                _committed_strokes.extend(_ready)
                _ready.clear()
                _committed.set()

threading.Thread(target=_net_thread,    daemon=True).start()
threading.Thread(target=_commit_watcher, daemon=True).start()

print(f"[diag] waiting for tablet input on {HOST}:{PORT} …")
_committed.wait(timeout=60)

if not _committed_strokes:
    print("[diag] timed out — no input received")
    sys.exit(1)

strokes = _committed_strokes
print(f"\n[diag] captured {len(strokes)} stroke(s)")
for i, s in enumerate(strokes):
    ps = [p[2] for p in s]
    print(f"  stroke {i}: {len(s)} pts  pressure min={min(ps)} max={max(ps)} avg={sum(ps)//len(ps)}")
    print(f"    raw  first={s[0][:2]}  last={s[-1][:2]}")
    tx, ty = _transform(s[0][0], s[0][1])
    print(f"    xfrm first=({tx:.0f},{ty:.0f})")

# ── transform all strokes → ink_data ──────────────────────────────────────────
ink_data = []
for pts in strokes:
    xy = [list(_transform(p[0], p[1])) for p in pts]
    if len(xy) >= 2:
        ink_data.append(xy)

print(f"\n[diag] ink_data: {len(ink_data)} strokes after transform")
if ink_data:
    all_x = [p[0] for s in ink_data for p in s]
    all_y = [p[1] for s in ink_data for p in s]
    print(f"  x range: {min(all_x):.0f} – {max(all_x):.0f}")
    print(f"  y range: {min(all_y):.0f} – {max(all_y):.0f}")
    print(f"  total points: {sum(len(s) for s in ink_data)}")

# ── save to files ─────────────────────────────────────────────────────────────
with open(DIAG_FILE, "w") as f:
    json.dump(ink_data, f, indent=2)
print(f"\n[diag] saved to {DIAG_FILE}")

with open(DIAG_RAW_FILE, "w") as f:
    json.dump(_all_raw, f)
print(f"[diag] raw pressure trace saved to {DIAG_RAW_FILE}  ({len(_all_raw)} points)")

# ── pressure analysis ──────────────────────────────────────────────────────────
t0 = _all_raw[0]["t"] if _all_raw else 0
print("\n[diag] pressure trace (p=0 means pen lift):")
prev_p = -1
for pt in _all_raw:
    p = pt["p"]
    # Only print transitions (lift/touch) and first/last
    if (prev_p == 0) != (p == 0):
        marker = "LIFT " if p == 0 else "TOUCH"
        print(f"  t={pt['t']-t0:.3f}s  {marker}  p={p}  x={pt['x']}  y={pt['y']}")
    prev_p = p

# ── run recognizer ─────────────────────────────────────────────────────────────
PS_EXE = r"C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe"

PS_SCRIPT = textwrap.dedent(r"""
    param([string]$DataFile)
    Add-Type -Path 'C:\Program Files\Common Files\microsoft shared\ink\Microsoft.Ink.dll'
    Add-Type -AssemblyName System.Drawing

    $allStrokes = ConvertFrom-Json (Get-Content -Raw -LiteralPath $DataFile)
    Write-Host "[ps] stroke count: $($allStrokes.Count)"

    $ink = New-Object Microsoft.Ink.Ink
    foreach ($strokePts in $allStrokes) {
        $pts = New-Object 'System.Drawing.Point[]' $strokePts.Count
        for ($i = 0; $i -lt $strokePts.Count; $i++) {
            $pts[$i] = New-Object System.Drawing.Point([int]$strokePts[$i][0], [int]$strokePts[$i][1])
        }
        $ink.CreateStroke($pts) | Out-Null
    }
    Write-Host "[ps] ink strokes: $($ink.Strokes.Count)"

    # Try all recognizers, print results from each
    $recognizers = New-Object Microsoft.Ink.Recognizers
    for ($ri = 0; $ri -lt $recognizers.Count; $ri++) {
        $r = $recognizers[$ri]
        if ($r.Name -match 'Gesture') { continue }
        $rc = $r.CreateRecognizerContext()
        $rc.Strokes = $ink.Strokes
        $status = [Microsoft.Ink.RecognitionStatus]::NoError
        try {
            $result = $rc.Recognize([ref]$status)
            $alts = ($result.GetAlternatesFromSelection() | Select-Object -First 5 |
                     ForEach-Object { $_.ToString() }) -join ' | '
            Write-Host "[ps] [$($r.Name)] top='$($result.TopString)'  alts: $alts"
        } catch {
            Write-Host "[ps] [$($r.Name)] ERROR: $($_.Exception.Message)"
        }
    }
""").strip()

ps_path = os.path.join(tempfile.gettempdir(), "penflow_diag.ps1")
with open(ps_path, "w") as f:
    f.write(PS_SCRIPT)

print("\n[diag] running recognizer on captured data …")
r = subprocess.run(
    [PS_EXE, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
     "-File", ps_path, DIAG_FILE],
    capture_output=True, text=True, timeout=30
)
print(r.stdout)
if r.stderr.strip():
    print("[ps stderr]", r.stderr.strip()[:500])
if r.returncode != 0:
    print(f"[diag] PS exited {r.returncode}")
