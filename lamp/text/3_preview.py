#!/usr/bin/env python3
"""
Stage 3: Preview - glyphs.json -> lamp commands (no device needed)
===================================================================
Renders text as lamp pen commands to stdout or a file.
Lets you inspect exactly what lamp will execute before deploying.

Usage:
  python 3_preview.py "Hello World" [options]

  Options:
    --x INT         Start X in display pixels (default 100)
    --y INT         Start Y in display pixels (default 900)
    --size INT      Font size in Hershey units (default 40, ~40px tall)
    --json PATH     glyphs.json to use (default: glyphs.json)
    --output PATH   Write commands to file instead of stdout
    --pipe          Format output for direct pipe:
                      cat commands.txt | ssh root@10.11.99.1 lamp

Output format (one lamp command per line):
  pen down X Y
  fastpen move X Y
  ...
  pen up
  pen down X Y
  ...

Example:
  python 3_preview.py "Hello" --size 50 | wc -l
  python 3_preview.py "Hello" --output /tmp/hello.lamp
  cat /tmp/hello.lamp | ssh root@10.11.99.1 lamp
"""

import sys
import os
import json
import argparse
import math

DEFAULT_JSON = os.path.join(os.path.dirname(__file__), "glyphs.json")
SENTINEL_X   = -50


def contours_to_flat(contours):
    flat = []
    for i, contour in enumerate(contours):
        if i > 0:
            flat.append([SENTINEL_X, 0])
        flat.extend(contour)
    return flat


def render_text(glyphs_data, text, ox, oy, size):
    """Yields lamp command strings for the given text."""
    meta   = glyphs_data["meta"]
    glyphs = glyphs_data["glyphs"]
    first  = glyphs_data["glyphs"][0]["code"]

    by_code = {g["code"]: g for g in glyphs}
    scale = size / meta.get("target_cap_height", 21)
    cx = ox

    for char in text:
        code = ord(char)
        g = by_code.get(code)
        if not g:
            cx += int(8 * scale)
            continue

        lb = g.get("lbearing", 0)
        rb = g.get("rbearing", 8)
        advance = int((rb - lb) * scale)
        contours = g.get("contours", [])

        if not contours:
            cx += advance + int(scale)
            continue

        flat = contours_to_flat(contours)
        pendown = False

        for pt in flat:
            gx, gy = pt[0], pt[1]
            if gx == SENTINEL_X:
                if pendown:
                    yield "pen up"
                    pendown = False
                continue
            px = cx + int((gx - lb) * scale)
            py = oy - int(gy * scale)
            if not pendown:
                yield f"pen down {px} {py}"
                pendown = True
            else:
                yield f"fastpen move {px} {py}"

        if pendown:
            yield "pen up"

        cx += advance + int(scale)


def main():
    p = argparse.ArgumentParser(description="Stage 3: Preview text as lamp commands")
    p.add_argument("text", help="Text to render")
    p.add_argument("--x",      type=int, default=100)
    p.add_argument("--y",      type=int, default=900)
    p.add_argument("--size",   type=int, default=40)
    p.add_argument("--json",   default=DEFAULT_JSON)
    p.add_argument("--output", default=None, help="Write to file instead of stdout")
    p.add_argument("--pipe",   action="store_true",
                   help="Print pipe-ready one-liner at end")
    args = p.parse_args()

    if not os.path.exists(args.json):
        print(f"ERROR: {args.json} not found. Run 1_ttf_to_json.py first.", file=sys.stderr)
        sys.exit(1)

    with open(args.json, "r", encoding="utf-8") as f:
        data = json.load(f)

    commands = list(render_text(data, args.text, args.x, args.y, args.size))

    if args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write("\n".join(commands) + "\n")
        print(f"Written {len(commands)} commands to {args.output}", file=sys.stderr)
        if args.pipe:
            host = "root@10.11.99.1"
            print(f"\nTo execute on device:", file=sys.stderr)
            print(f"  cat {args.output} | ssh {host} lamp", file=sys.stderr)
    else:
        for cmd in commands:
            print(cmd)
        print(f"\n# {len(commands)} commands  text={repr(args.text)}  x={args.x} y={args.y} size={args.size}",
              file=sys.stderr)


if __name__ == "__main__":
    main()
