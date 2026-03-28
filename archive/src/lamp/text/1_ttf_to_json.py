#!/usr/bin/env python3
"""
Stage 1: TTF/OTF -> glyphs.json
================================
Loads a font file, extracts glyph outlines for ASCII 32-126,
flattens all Bezier curves to polyline segments, normalizes
coordinates so cap-height = 21 units, and writes glyphs.json.

glyphs.json is the human-editable intermediate. You can:
  - Inspect any glyph's stroke data
  - Delete glyphs you don't want
  - Hand-edit stroke points
  - Merge glyphs from different fonts
  - Run 2_json_to_header.py when satisfied

Usage:
  pip install fonttools
  python 1_ttf_to_json.py [font.ttf] [options]

  Options:
    --tolerance FLOAT   Curve flatness in target units (default 1.5, lower=smoother)
    --output PATH       Output JSON path (default: glyphs.json)
    --chars STRING      Only extract these characters (default: all ASCII 32-126)

Downloads URW Century Schoolbook (C059-Roman, OFL license) if no font given.
"""

import sys
import os
import math
import json
import argparse
import urllib.request
import zipfile
import io

try:
    from fontTools.ttLib import TTFont
    from fontTools.pens.recordingPen import RecordingPen
except ImportError:
    print("ERROR: fonttools not installed.  Run: pip install fonttools")
    sys.exit(1)

ASCII_FIRST = 32
ASCII_LAST  = 126
TARGET_CAP_HEIGHT = 21
DEFAULT_TOLERANCE = 1.5
SENTINEL = [-50, 0]

FONT_URL      = "https://github.com/ArtifexSoftware/urw-base35-fonts/archive/refs/heads/master.zip"
FONT_FILENAME = "C059-Roman.ttf"


# ---------------------------------------------------------------------------
# Bezier flattening
# ---------------------------------------------------------------------------

def _lerp(a, b, t):
    return (a[0]+(b[0]-a[0])*t, a[1]+(b[1]-a[1])*t)

def _flatten_cubic(p0, p1, p2, p3, tol, out):
    dx, dy = p3[0]-p0[0], p3[1]-p0[1]
    ln = math.hypot(dx, dy)
    if ln < 1e-9:
        d1 = math.hypot(p1[0]-p0[0], p1[1]-p0[1])
        d2 = math.hypot(p2[0]-p0[0], p2[1]-p0[1])
    else:
        d1 = abs(dx*(p0[1]-p1[1]) - dy*(p0[0]-p1[0])) / ln
        d2 = abs(dx*(p0[1]-p2[1]) - dy*(p0[0]-p2[0])) / ln
    if max(d1, d2) <= tol:
        out.append(p3); return
    m01=_lerp(p0,p1,.5); m12=_lerp(p1,p2,.5); m23=_lerp(p2,p3,.5)
    m012=_lerp(m01,m12,.5); m123=_lerp(m12,m23,.5); mid=_lerp(m012,m123,.5)
    _flatten_cubic(p0,m01,m012,mid,tol,out)
    _flatten_cubic(mid,m123,m23,p3,tol,out)

def _flatten_quad(p0, p1, p2, tol, out):
    dx, dy = p2[0]-p0[0], p2[1]-p0[1]
    ln = math.hypot(dx, dy)
    d = (abs(dx*(p0[1]-p1[1]) - dy*(p0[0]-p1[0])) / ln) if ln > 1e-9 else math.hypot(p1[0]-p0[0], p1[1]-p0[1])
    if d <= tol:
        out.append(p2); return
    m01=_lerp(p0,p1,.5); m12=_lerp(p1,p2,.5); mid=_lerp(m01,m12,.5)
    _flatten_quad(p0,m01,mid,tol,out)
    _flatten_quad(mid,m12,p2,tol,out)

def recording_to_contours(recording, tol):
    """Returns list of contours; each contour is list of (x,y) floats."""
    contours, current = [], []
    for op, args in recording.value:
        if op == "moveTo":
            if current: contours.append(current)
            current = [args[0]]
        elif op == "lineTo":
            current.append(args[0])
        elif op == "qCurveTo":
            pts = [current[-1]] + list(args)
            while len(pts) >= 3:
                p0, p1 = pts[0], pts[1]
                p2 = pts[2] if len(pts)==3 else ((pts[1][0]+pts[2][0])/2,(pts[1][1]+pts[2][1])/2)
                sub=[]
                _flatten_quad(p0,p1,p2,tol,sub)
                current.extend(sub)
                pts = [p2]+pts[2:]
        elif op == "curveTo":
            p0 = current[-1]; p1,p2,p3 = args
            sub=[]
            _flatten_cubic(p0,p1,p2,p3,tol,sub)
            current.extend(sub)
        elif op in ("closePath","endPath"):
            if current:
                if len(current)>1 and math.hypot(current[-1][0]-current[0][0], current[-1][1]-current[0][1]) > 0.5:
                    current.append(current[0])
                contours.append(current)
                current=[]
    if current: contours.append(current)
    return contours


# ---------------------------------------------------------------------------
# Font metrics
# ---------------------------------------------------------------------------

def get_cap_height(font):
    os2 = font.get("OS/2")
    if os2 and getattr(os2,"sCapHeight",0) and os2.sCapHeight > 0:
        return os2.sCapHeight
    cmap = font.getBestCmap()
    if cmap and ord("H") in cmap:
        gset = font.getGlyphSet()
        rec = RecordingPen()
        gset[cmap[ord("H")]].draw(rec)
        ys = [pt[1] for _,args in rec.value for pt in args if isinstance(pt,tuple) and len(pt)==2]
        if ys: return max(ys)
    return font["head"].unitsPerEm


# ---------------------------------------------------------------------------
# Glyph extraction
# ---------------------------------------------------------------------------

def extract_glyph(font, gset, cmap, char, tol_fu, scale):
    code = ord(char)
    hmtx = font["hmtx"].metrics
    upm  = font["head"].unitsPerEm

    if char == " ":
        gname = cmap.get(code)
        aw = hmtx[gname][0] if gname and gname in hmtx else int(upm*0.5)
        return {"char": char, "code": code,
                "lbearing": 0, "rbearing": int(round(aw*scale)),
                "contours": []}

    gname = cmap.get(code)
    if not gname:
        return {"char": char, "code": code,
                "lbearing": 0, "rbearing": int(round(upm*0.5*scale)),
                "contours": [], "missing": True}

    aw_fu, lsb_fu = hmtx.get(gname, (upm, 0))

    rec = RecordingPen()
    try:
        gset[gname].draw(rec)
    except Exception:
        return {"char": char, "code": code,
                "lbearing": 0, "rbearing": int(round(aw_fu*scale)),
                "contours": []}

    raw_contours = recording_to_contours(rec, tol_fu)

    # Scale and clamp to signed-char range (avoid -50 sentinel)
    contours_out = []
    for contour in raw_contours:
        pts = []
        for x, y in contour:
            ix = int(round(x*scale))
            iy = int(round(y*scale))
            ix = max(-49, min(127, ix))
            iy = max(-128, min(127, iy))
            pts.append([ix, iy])
        if pts:
            contours_out.append(pts)

    return {
        "char":      char,
        "code":      code,
        "lbearing":  int(round(lsb_fu*scale)),
        "rbearing":  int(round(aw_fu*scale)),
        "contours":  contours_out,
    }


# ---------------------------------------------------------------------------
# Font download
# ---------------------------------------------------------------------------

def download_font(dest):
    print(f"Downloading URW C059-Roman (OFL) from GitHub...")
    try:
        with urllib.request.urlopen(FONT_URL, timeout=60) as r:
            data = r.read()
    except Exception as e:
        print(f"ERROR: Download failed: {e}")
        print("Pass a local font path as argument instead.")
        sys.exit(1)
    with zipfile.ZipFile(io.BytesIO(data)) as zf:
        candidates = [n for n in zf.namelist() if n.endswith(".ttf") and "C059" in n]
        if not candidates:
            print("ERROR: C059 font not found in archive")
            sys.exit(1)
        font_data = zf.read(candidates[0])
        print(f"  Extracted: {candidates[0]}")
    with open(dest, "wb") as f:
        f.write(font_data)
    print(f"  Saved: {dest}")


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

def main():
    p = argparse.ArgumentParser(description="Stage 1: TTF/OTF -> glyphs.json")
    p.add_argument("font", nargs="?", help="Font file path (downloads C059-Roman if omitted)")
    p.add_argument("--tolerance", type=float, default=DEFAULT_TOLERANCE,
                   help=f"Curve flatness in target units (default {DEFAULT_TOLERANCE})")
    p.add_argument("--output", default=os.path.join(os.path.dirname(__file__), "glyphs.json"),
                   help="Output JSON path (default: glyphs.json)")
    p.add_argument("--chars", default=None,
                   help="Only extract these characters, e.g. --chars 'ABCabc123'")
    args = p.parse_args()

    font_path = args.font
    if not font_path:
        font_path = os.path.join(os.path.dirname(__file__), FONT_FILENAME)
        if not os.path.exists(font_path):
            download_font(font_path)

    print(f"Loading: {font_path}")
    font  = TTFont(font_path)
    upm   = font["head"].unitsPerEm
    cap_h = get_cap_height(font)
    scale = TARGET_CAP_HEIGHT / cap_h
    tol_fu = args.tolerance / scale

    print(f"  UPM={upm}  cap_height={cap_h}fu  scale={scale:.5f}  tol={tol_fu:.1f}fu")

    cmap = font.getBestCmap()
    gset = font.getGlyphSet()

    if args.chars:
        codes = sorted(set(ord(c) for c in args.chars if ASCII_FIRST <= ord(c) <= ASCII_LAST))
    else:
        codes = list(range(ASCII_FIRST, ASCII_LAST+1))

    glyphs = []
    missing = []
    for code in codes:
        g = extract_glyph(font, gset, cmap, chr(code), tol_fu, scale)
        glyphs.append(g)
        if not g["contours"] and g["char"] != " ":
            missing.append(repr(g["char"]))

    output = {
        "meta": {
            "font":            os.path.basename(font_path),
            "upm":             upm,
            "cap_height_fu":   cap_h,
            "scale":           scale,
            "tolerance_units": args.tolerance,
            "target_cap_height": TARGET_CAP_HEIGHT,
            "sentinel":        SENTINEL,
            "note": (
                "contours: list of polyline contours per glyph. "
                "Each contour is a list of [x,y] int pairs. "
                "Separate contours become separate pen strokes (pen up between them). "
                "Coordinates: X right, Y up, origin at baseline-left. "
                "Cap height = 21 units."
            ),
        },
        "glyphs": glyphs,
    }

    out_path = args.output
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(output, f, indent=2, ensure_ascii=True)

    print(f"Written: {out_path}  ({len(glyphs)} glyphs)")
    if missing:
        print(f"  Missing (blank): {', '.join(missing)}")
    print()
    print("Next: review/edit glyphs.json, then run 2_json_to_header.py")


if __name__ == "__main__":
    main()
