#!/usr/bin/env python3
"""
penflow_viz.py — penflow stroke visualizer

Fixed-size window (never resizes on orientation change).
The canvas area is always CANVAS_W × CANVAS_H pixels; strokes are
letterboxed/fitted inside.  Rotation and mirror only change the transform.

Toolbar below canvas:
  Row 0 — Rotation:   [0°] [90°] [180°] [270°]
  Row 1 — Mirror:     [Mirror X]  [Mirror Y]
  Row 2 — Controls:   [p-thresh slider]   [Clear]  [Save]

Keys: R=cycle rotation  X=mirror-x  Y=mirror-y  C=clear  S=save  Q/Esc=quit
"""

import sys, threading, datetime, time
import pygame
from penflow_client import StrokeClient

# ── connection ────────────────────────────────────────────────────────────────
HOST = sys.argv[1] if len(sys.argv) > 1 else "10.11.99.1"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 2222

# ── RM2 display space (portrait, as sent by server) ───────────────────────────
RM_W, RM_H = 1404, 1872
P_MAX = 4095
BG_COLOR = (252, 252, 248)

# ── fixed window canvas size — never changes ──────────────────────────────────
# Landscape 3:4 ratio matching RM2 held landscape (1872×1404 at 50%)
CANVAS_W = 936   # half of 1872
CANVAS_H = 702   # half of 1404

# ── orientation state ─────────────────────────────────────────────────────────
# Default: device held landscape, power button bottom-left
# 180° + mirror_y produces correct strokes (confirmed previously)
_rotation = 180   # 0 / 90 / 180 / 270
_mirror_x = False
_mirror_y = True
_p_thresh = 50

# ── transform ─────────────────────────────────────────────────────────────────
#
# Map RM2 display-space (x, y) → canvas pixel (sx, sy).
#
# Step 1: apply rotation to get (rx, ry) in a space of size (rw × rh)
# Step 2: apply mirror within that rotated space
# Step 3: scale into CANVAS_W × CANVAS_H with letterbox fit

def transform(x, y):
    if _rotation == 0:
        rx, ry, rw, rh = x,          y,          RM_W, RM_H
    elif _rotation == 90:
        rx, ry, rw, rh = RM_H-1-y,   x,          RM_H, RM_W
    elif _rotation == 180:
        rx, ry, rw, rh = RM_W-1-x,   RM_H-1-y,   RM_W, RM_H
    else:  # 270
        rx, ry, rw, rh = y,           RM_W-1-x,   RM_H, RM_W

    if _mirror_x: rx = rw - 1 - rx
    if _mirror_y: ry = rh - 1 - ry

    # letterbox-fit (rw × rh) → (CANVAS_W × CANVAS_H)
    scale = min(CANVAS_W / rw, CANVAS_H / rh)
    ox = (CANVAS_W - rw * scale) / 2
    oy = (CANVAS_H - rh * scale) / 2
    return int(ox + rx * scale), int(oy + ry * scale)

# ── pressure helpers ──────────────────────────────────────────────────────────

def p_width(p):
    return max(1, int(round(1 + (p / P_MAX) * 5)))

def p_color(p):
    v = int(200 - (p / P_MAX) * 180)
    return (v, v, v)

# ── shared state ──────────────────────────────────────────────────────────────
_lock         = threading.Lock()
_strokes      = []   # completed stroke point-lists  [(x,y,p), ...]
_cur_raw      = []   # raw points accumulating for current stroke
_last_raw_t   = 0.0  # monotonic time of last raw point
_status       = "connecting..."
_stroke_count = 0
_dropped      = 0

RAW_STROKE_GAP = 0.25   # seconds gap between raw points → new stroke
RAW_MIN_P      = 30     # discard hover points below this pressure

# ── raw → stroke flush thread (for raw-server mode) ──────────────────────────

def _raw_flush_thread():
    """Periodically flush _cur_raw into _strokes when pen lifts."""
    global _stroke_count
    while True:
        time.sleep(0.05)
        now = time.monotonic()
        with _lock:
            if _cur_raw and (now - _last_raw_t) >= RAW_STROKE_GAP:
                pts = list(_cur_raw)
                _cur_raw.clear()
                if len(pts) >= 2:
                    _strokes.append(pts)
                    _stroke_count += 1
                    _status_set(f"connected  strokes={_stroke_count}  dropped={_dropped}")

def _status_set(s):   # must be called with _lock held
    global _status
    _status = s

# ── network thread ────────────────────────────────────────────────────────────

def net_thread():
    global _stroke_count, _dropped, _last_raw_t

    def on_connect():
        with _lock: _status_set(f"connected  {HOST}:{PORT}")

    def on_disconnect():
        with _lock: _status_set("reconnecting...")

    for ev in StrokeClient(HOST, PORT).events_forever(
            on_connect=on_connect, on_disconnect=on_disconnect):
        t = ev.get("type")
        now = time.monotonic()

        if t == "stroke":
            pts = ev["pts"]
            if len(pts) < 2: continue
            max_p = max(p[2] for p in pts)
            if max_p < _p_thresh:
                with _lock:
                    _dropped += 1
                    _status_set(f"dropped (p_max={max_p} < thresh={_p_thresh})")
                continue
            with _lock:
                _strokes.append(pts)
                _stroke_count += 1
                _status_set(f"connected  strokes={_stroke_count}  dropped={_dropped}")

        elif t == "raw":
            x, y, p = ev["x"], ev["y"], ev["p"]
            if p < RAW_MIN_P:
                continue
            with _lock:
                # gap = new stroke boundary
                if _cur_raw and (now - _last_raw_t) >= RAW_STROKE_GAP:
                    pts = list(_cur_raw)
                    _cur_raw.clear()
                    if len(pts) >= 2:
                        _strokes.append(pts)
                        _stroke_count += 1
                        _status_set(f"connected  strokes={_stroke_count}  dropped={_dropped}")
                _cur_raw.append((x, y, p))
                _last_raw_t = now

# ── canvas painting ───────────────────────────────────────────────────────────

def new_canvas():
    s = pygame.Surface((CANVAS_W, CANVAS_H))
    s.fill(BG_COLOR)
    return s

def paint_stroke(surf, pts):
    for i in range(1, len(pts)):
        x1, y1 = transform(pts[i-1][0], pts[i-1][1])
        x2, y2 = transform(pts[i][0],   pts[i][1])
        p = pts[i][2]
        pygame.draw.line(surf, p_color(p), (x1, y1), (x2, y2), p_width(p))

def full_redraw(surf):
    surf.fill(BG_COLOR)
    with _lock:
        ss = list(_strokes)
    for pts in ss:
        paint_stroke(surf, pts)

# ── widgets (toolbar-local coords) ────────────────────────────────────────────

class Btn:
    def __init__(self, label, x, y, w, h=24):
        self.label  = label
        self.r      = pygame.Rect(x, y, w, h)
        self.active = False

    def draw(self, surf, font):
        bg  = (55, 125, 205) if self.active else (200, 200, 198)
        fg  = (255, 255, 255) if self.active else (20, 20, 20)
        pygame.draw.rect(surf, bg,         self.r, border_radius=4)
        pygame.draw.rect(surf, (100,100,100), self.r, 1, border_radius=4)
        t = font.render(self.label, True, fg)
        surf.blit(t, (self.r.x + (self.r.w - t.get_width())  // 2,
                      self.r.y + (self.r.h - t.get_height()) // 2))

    def hit(self, lx, ly):
        return self.r.collidepoint(lx, ly)


class Sld:
    def __init__(self, label, x, y, w, vmin, vmax, value):
        self.label = label
        self.x, self.y, self.w = x, y, w
        self.vmin, self.vmax = vmin, vmax
        self.value = value
        self._drag = False

    def _kx(self):
        t = (self.value - self.vmin) / (self.vmax - self.vmin)
        return self.x + int(t * self.w)

    def draw(self, surf, font):
        cy = self.y + 16
        pygame.draw.rect(surf, (160,160,158), (self.x, cy-2, self.w, 4), border_radius=2)
        kx = self._kx()
        pygame.draw.rect(surf, (55,125,205), (self.x, cy-2, kx-self.x, 4), border_radius=2)
        pygame.draw.circle(surf, (55,125,205), (kx, cy), 7)
        pygame.draw.circle(surf, (240,240,240), (kx, cy), 4)
        lbl = font.render(f"{self.label}: {self.value}", True, (30,30,30))
        surf.blit(lbl, (self.x, self.y))

    def handle(self, ev, lx, ly):
        cy = self.y + 16
        hit = abs(ly - cy) <= 10 and self.x <= lx <= self.x + self.w
        if ev.type == pygame.MOUSEBUTTONDOWN and ev.button == 1 and hit:
            self._drag = True
        if ev.type == pygame.MOUSEBUTTONUP:
            self._drag = False
        if self._drag and ev.type == pygame.MOUSEMOTION:
            t = max(0.0, min(1.0, (lx - self.x) / self.w))
            self.value = int(self.vmin + t * (self.vmax - self.vmin))
            return True
        return False

# ── toolbar layout ────────────────────────────────────────────────────────────
ROW_H    = 34
TB_ROWS  = 3
TOOLBAR_H = ROW_H * TB_ROWS
PAD = 8

def _ry(row):   # toolbar-local top-y for row
    return row * ROW_H + 5

def make_widgets():
    # Row 0: rotation radio
    rot_btns = [Btn(f"{d}°", PAD + i*68, _ry(0), 62) for i, d in enumerate((0,90,180,270))]
    rot_btns[[0,90,180,270].index(_rotation)].active = True

    # Row 1: mirror toggles
    mx_btn = Btn("Mirror X  [X]", PAD,       _ry(1), 130)
    my_btn = Btn("Mirror Y  [Y]", PAD + 136, _ry(1), 130)
    mx_btn.active = _mirror_x
    my_btn.active = _mirror_y

    # Row 2: p-thresh slider + clear + save
    pt_sld = Sld("p-thresh", PAD, _ry(2), 200, 0, 500, _p_thresh)
    cl_btn = Btn("Clear [C]", PAD + 210, _ry(2) + 4, 90, 22)
    sv_btn = Btn("Save  [S]", PAD + 308, _ry(2) + 4, 90, 22)

    return rot_btns, mx_btn, my_btn, pt_sld, cl_btn, sv_btn

# ── main ──────────────────────────────────────────────────────────────────────

def main():
    global _rotation, _mirror_x, _mirror_y, _p_thresh

    pygame.init()
    font = pygame.font.SysFont("monospace", 12)

    WIN_W = CANVAS_W
    WIN_H = CANVAS_H + TOOLBAR_H

    screen = pygame.display.set_mode((WIN_W, WIN_H))
    pygame.display.set_caption("penflow visualizer")

    canvas = new_canvas()
    drawn_sc = 0

    rot_btns, mx_btn, my_btn, pt_sld, cl_btn, sv_btn = make_widgets()

    threading.Thread(target=net_thread,        daemon=True).start()
    threading.Thread(target=_raw_flush_thread, daemon=True).start()
    clock = pygame.time.Clock()

    needs_redraw = False

    while True:
        needs_redraw = False

        for ev in pygame.event.get():
            if ev.type == pygame.QUIT:
                pygame.quit(); sys.exit()

            # toolbar-local mouse coords (canvas is at y=0..CANVAS_H)
            lx = ev.pos[0] if hasattr(ev, 'pos') else 0
            ly = (ev.pos[1] - CANVAS_H) if hasattr(ev, 'pos') else 0

            if pt_sld.handle(ev, lx, ly):
                _p_thresh = pt_sld.value

            if ev.type == pygame.KEYDOWN:
                k = ev.key
                if k in (pygame.K_ESCAPE, pygame.K_q):
                    pygame.quit(); sys.exit()
                if k == pygame.K_r:
                    _rotation = {0:90, 90:180, 180:270, 270:0}[_rotation]
                    for i,b in enumerate(rot_btns):
                        b.active = ([0,90,180,270][i] == _rotation)
                    needs_redraw = True
                if k == pygame.K_x:
                    _mirror_x = not _mirror_x; mx_btn.active = _mirror_x
                    needs_redraw = True
                if k == pygame.K_y:
                    _mirror_y = not _mirror_y; my_btn.active = _mirror_y
                    needs_redraw = True
                if k == pygame.K_c:
                    with _lock: _strokes.clear(); _cur_raw.clear()
                    drawn_sc = 0; canvas.fill(BG_COLOR)
                if k == pygame.K_s:
                    fname = f"penflow_{datetime.datetime.now():%Y%m%d_%H%M%S}.png"
                    pygame.image.save(canvas, fname)
                    print(f"[penflow] saved {fname}")

            if ev.type == pygame.MOUSEBUTTONDOWN and ev.button == 1:
                for i, btn in enumerate(rot_btns):
                    if btn.hit(lx, ly):
                        nr = [0,90,180,270][i]
                        if nr != _rotation:
                            _rotation = nr
                            for j,b in enumerate(rot_btns):
                                b.active = ([0,90,180,270][j] == _rotation)
                            needs_redraw = True
                if mx_btn.hit(lx, ly):
                    _mirror_x = not _mirror_x; mx_btn.active = _mirror_x
                    needs_redraw = True
                if my_btn.hit(lx, ly):
                    _mirror_y = not _mirror_y; my_btn.active = _mirror_y
                    needs_redraw = True
                if cl_btn.hit(lx, ly):
                    with _lock: _strokes.clear(); _cur_raw.clear()
                    drawn_sc = 0; canvas.fill(BG_COLOR)
                if sv_btn.hit(lx, ly):
                    fname = f"penflow_{datetime.datetime.now():%Y%m%d_%H%M%S}.png"
                    pygame.image.save(canvas, fname)
                    print(f"[penflow] saved {fname}")

        # incremental paint new strokes (no resize, canvas is always fixed)
        if needs_redraw:
            full_redraw(canvas)
            with _lock:
                drawn_sc = len(_strokes)
        else:
            with _lock:
                new_s = _strokes[drawn_sc:]
            for pts in new_s:
                paint_stroke(canvas, pts)
            drawn_sc += len(new_s)

        # ── draw frame ────────────────────────────────────────────────────────
        screen.blit(canvas, (0, 0))

        tb = pygame.Surface((WIN_W, TOOLBAR_H))
        tb.fill((215, 215, 213))

        for btn in rot_btns: btn.draw(tb, font)
        mx_btn.draw(tb, font)
        my_btn.draw(tb, font)
        pt_sld.draw(tb, font)
        cl_btn.draw(tb, font)
        sv_btn.draw(tb, font)

        # row dividers
        for r in range(1, TB_ROWS):
            pygame.draw.line(tb, (185,185,183), (0, r*ROW_H), (WIN_W, r*ROW_H))

        # status line (right side of row 2)
        with _lock: st = _status
        stxt = font.render(st, True, (50,50,50))
        tb.blit(stxt, (PAD + 410, _ry(2) + 8))

        # canvas info (right side of row 0)
        info = font.render(
            f"canvas {CANVAS_W}×{CANVAS_H}   rot={_rotation}°  "
            f"mx={'on' if _mirror_x else 'off'}  my={'on' if _mirror_y else 'off'}",
            True, (80,80,80))
        tb.blit(info, (PAD + 290, _ry(0) + 5))

        screen.blit(tb, (0, CANVAS_H))
        pygame.display.flip()
        clock.tick(60)


if __name__ == "__main__":
    main()
