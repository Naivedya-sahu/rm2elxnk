#!/usr/bin/env bash
# build.sh — Cross-compile lamp and/or genie for ARM
#
# Runs from Windows Git Bash OR directly inside WSL.
# When invoked from Git Bash, it auto-reinvokes itself inside WSL so
# arm-linux-gnueabihf-gcc (a Linux binary) is available.
#
# Usage:
#   bash scripts/build.sh          # build both
#   bash scripts/build.sh lamp     # build only lamp
#   bash scripts/build.sh genie    # build only genie
#   bash scripts/build.sh debug    # debug builds (unstripped, -g -O0)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$SCRIPT_DIR/.."

# ── WSL auto-reinvoke (Git Bash / MSYS2 → WSL) ───────────────────────────────
# uname -s on Git Bash returns MINGW64_NT-... or MSYS_NT-...
# uname -s inside WSL returns Linux
_OS="$(uname -s 2>/dev/null || true)"
if [[ "$_OS" == MINGW* || "$_OS" == MSYS* ]]; then
    if ! command -v wsl.exe &>/dev/null; then
        echo "ERROR: WSL not found. Install WSL2 with Ubuntu and run:"
        echo "  wsl sudo apt install gcc-arm-linux-gnueabihf"
        exit 1
    fi
    # Git Bash mounts drives as /d/... ; WSL mounts them as /mnt/d/...
    # MSYS_NO_PATHCONV=1 stops Git Bash from rewriting the /mnt/... path
    # into a Windows path before handing it to wsl.exe (a Windows binary).
    WSL_SCRIPT="/mnt${SCRIPT_DIR}/build.sh"
    echo "[build] Git Bash detected — reinvoking inside WSL..."
    MSYS_NO_PATHCONV=1 exec wsl.exe -- bash "$WSL_SCRIPT" "$@"
fi

TARGET="${1:-all}"
DEBUG=0
[[ "$TARGET" == "debug" ]] && { DEBUG=1; TARGET="all"; }

# ── Toolchain check ───────────────────────────────────────────────────────────
if ! command -v arm-linux-gnueabihf-gcc &>/dev/null; then
    echo "ERROR: arm-linux-gnueabihf-gcc not found."
    echo "  Run inside WSL: sudo apt install gcc-arm-linux-gnueabihf"
    exit 1
fi

CC="arm-linux-gnueabihf-gcc"
STRIP="arm-linux-gnueabihf-strip"
CFLAGS="-march=armv7-a -mfpu=neon -mfloat-abi=hard -std=c99 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter"

if [[ "$DEBUG" -eq 1 ]]; then
    CFLAGS="$CFLAGS -g -O0 -DDEBUG"
    SUFFIX="_debug"
else
    CFLAGS="$CFLAGS -O2"
    SUFFIX=""
fi

build_lamp() {
    echo "[build] lamp..."
    cd "$ROOT/lamp"
    $CC $CFLAGS lamp.c -o "lamp_rm2${SUFFIX}" -lm
    [[ "$DEBUG" -eq 0 ]] && $STRIP "lamp_rm2${SUFFIX}"
    SIZE=$(du -h "lamp_rm2${SUFFIX}" | cut -f1)
    echo "  → lamp/lamp_rm2${SUFFIX}  ($SIZE)"
    cd "$ROOT"
}

build_genie() {
    echo "[build] genie..."
    cd "$ROOT/genie"
    $CC $CFLAGS genie.c -o "genie_rm2${SUFFIX}" -lm
    [[ "$DEBUG" -eq 0 ]] && $STRIP "genie_rm2${SUFFIX}"
    SIZE=$(du -h "genie_rm2${SUFFIX}" | cut -f1)
    echo "  → genie/genie_rm2${SUFFIX}  ($SIZE)"
    cd "$ROOT"
}

# ── Verify output is ARM before deploying ─────────────────────────────────────
verify_arm() {
    local bin="$1"
    local info
    info=$(file "$bin" 2>/dev/null || echo "unknown")
    if echo "$info" | grep -q "ARM"; then
        echo "  ✓ $bin: ARM ELF"
    else
        echo "  WARNING: $bin may not be ARM: $info"
    fi
}

case "$TARGET" in
    lamp)  build_lamp ;;
    genie) build_genie ;;
    *)     build_lamp && build_genie ;;
esac

echo ""
echo "[build] Verifying outputs..."
[[ "$TARGET" == "all" || "$TARGET" == "lamp"  ]] && verify_arm "$ROOT/lamp/lamp_rm2${SUFFIX}"
[[ "$TARGET" == "all" || "$TARGET" == "genie" ]] && verify_arm "$ROOT/genie/genie_rm2${SUFFIX}"
echo "[build] Done."
