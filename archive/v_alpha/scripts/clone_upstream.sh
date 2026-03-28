#!/usr/bin/env bash
# clone_upstream.sh — Clone upstream repos into upstream/ for local forking.
# Run once from the rm2elxnk/ directory.
# These are read-only references. Our forks live in lamp/ and genie/.
#
# Usage:  bash scripts/clone_upstream.sh
#         bash scripts/clone_upstream.sh --shallow   (faster, no history)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$SCRIPT_DIR/.."
UPSTREAM="$ROOT/upstream"

SHALLOW=0
[[ "${1:-}" == "--shallow" ]] && SHALLOW=1

clone_or_update() {
    local name="$1"
    local url="$2"
    local dest="$UPSTREAM/$name"

    if [[ -d "$dest/.git" ]]; then
        echo "[upstream] $name already cloned — fetching updates..."
        git -C "$dest" fetch --quiet origin
        echo "  OK"
    else
        echo "[upstream] Cloning $name..."
        if [[ "$SHALLOW" -eq 1 ]]; then
            git clone --depth=1 "$url" "$dest"
        else
            git clone "$url" "$dest"
        fi
        echo "  OK → $dest"
    fi
}

# ── Confirmed repos ────────────────────────────────────────────────────────────

# rmkit — core toolkit. Contains lamp.cpy and genie.cpy as source reference.
# Our lamp/ and genie/ forks are pure C rewrites informed by this.
clone_or_update "rmkit"              "https://github.com/rmkit-dev/rmkit.git"

# remarkable_mouse (Evidlo) — Python daemon that maps RM2 touch to USB HID mouse.
# Used in Phase 2 for live input streaming reference implementation.
clone_or_update "remarkable_mouse"   "https://github.com/Evidlo/remarkable_mouse.git"

# ── Repos to verify before uncommenting ───────────────────────────────────────
# These URLs need confirmation against current RM2 community links.
# Uncomment after verifying the URL is correct.

# iago — service/daemon manager for reMarkable 2 (no Toltec required).
# Provides the daemon lifecycle management pattern we're replicating.
# TODO: verify URL before enabling
# clone_or_update "iago"             "https://github.com/rM-self-serve/iago.git"

# remouseable — Go-based RM2 mouse driver (alternative to remarkable_mouse).
# Used for Phase 2 stroke capture reference.
# TODO: verify URL before enabling
# clone_or_update "remouseable"      "https://github.com/kevinconway/remouseable.git"

# ── Print reference paths ──────────────────────────────────────────────────────
echo ""
echo "[upstream] Done. Reference paths:"
echo "  rmkit lamp source   : upstream/rmkit/src/apps/lamp.cpy"
echo "  rmkit genie source  : upstream/rmkit/src/apps/genie.cpy  (if present)"
echo "  rmkit mxcfb header  : upstream/rmkit/src/mxcfb.h  (if present)"
echo "  remarkable_mouse    : upstream/remarkable_mouse/"
echo ""
echo "Our forks live in:"
echo "  lamp/lamp.c   — fork of rmkit lamp, adds erasure + TCP server + 32bpp"
echo "  genie/genie.c — fork of rmkit genie, removes rm2fb/libevdev deps"
