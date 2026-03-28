#!/usr/bin/env bash
# deploy.sh — Build, push binaries + service files to RM2, enable services.
#
# /opt/bin is created by deploy if absent (root access required, confirmed working).
#
# Usage:
#   bash scripts/deploy.sh              # build + deploy both
#   bash scripts/deploy.sh lamp         # lamp only
#   bash scripts/deploy.sh genie        # genie only
#   bash scripts/deploy.sh --no-build   # skip build, just SCP existing binaries
#   bash scripts/deploy.sh --services   # also install/reload systemd services
#   bash scripts/deploy.sh --enable     # install services AND enable autostart

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$SCRIPT_DIR/.."

RM_HOST="${RM_IP:-10.11.99.1}"
RM_USER="${RM_USER:-root}"
RM_BIN="/opt/bin"     # mkdir -p run at deploy time; root access creates it fine
SSH_OPTS="-o StrictHostKeyChecking=no -o ConnectTimeout=5"

TARGET="all"
BUILD=1
SERVICES=0
ENABLE=0

for arg in "$@"; do
    case "$arg" in
        lamp|genie) TARGET="$arg" ;;
        --no-build)  BUILD=0       ;;
        --services)  SERVICES=1    ;;
        --enable)    SERVICES=1; ENABLE=1 ;;
        --help)
            echo "Usage: deploy.sh [lamp|genie] [--no-build] [--services] [--enable]"
            exit 0 ;;
        *) echo "Unknown arg: $arg"; exit 1 ;;
    esac
done

# ── Connectivity check ────────────────────────────────────────────────────────
echo "[deploy] Checking RM2 connectivity ($RM_HOST)..."
if ! ssh $SSH_OPTS "$RM_USER@$RM_HOST" "echo ok" &>/dev/null; then
    echo "ERROR: Cannot reach RM2 at $RM_HOST via SSH."
    echo "  Check USB cable and that SSH is enabled on RM2."
    exit 1
fi
echo "  Connected."

# ── Build ─────────────────────────────────────────────────────────────────────
if [[ "$BUILD" -eq 1 ]]; then
    bash "$SCRIPT_DIR/build.sh" "$TARGET"
fi

# ── Create deploy directory on RM2 ───────────────────────────────────────────
ssh $SSH_OPTS "$RM_USER@$RM_HOST" "mkdir -p '$RM_BIN'"

# ── SCP binaries ──────────────────────────────────────────────────────────────
deploy_binary() {
    local name="$1"
    local src="$ROOT/$name/${name}_rm2"
    local dst="$RM_BIN/$name"

    if [[ ! -f "$src" ]]; then
        echo "  ERROR: $src not found (build first)"
        return 1
    fi

    echo "[deploy] $name → $RM_HOST:$dst"
    scp $SSH_OPTS "$src" "$RM_USER@$RM_HOST:$dst"
    ssh $SSH_OPTS "$RM_USER@$RM_HOST" "chmod +x '$dst'"

    # Verify it's ARM ELF
    file_out=$(ssh $SSH_OPTS "$RM_USER@$RM_HOST" "file '$dst' 2>/dev/null || echo unknown")
    echo "  Device reports: $file_out"
}

[[ "$TARGET" == "all" || "$TARGET" == "lamp"  ]] && deploy_binary "lamp"
[[ "$TARGET" == "all" || "$TARGET" == "genie" ]] && deploy_binary "genie"

# ── Service files ─────────────────────────────────────────────────────────────
if [[ "$SERVICES" -eq 1 ]]; then
    echo ""
    echo "[deploy] Installing systemd service files..."

    for svc in lamp genie; do
        src="$ROOT/services/$svc.service"
        [[ ! -f "$src" ]] && continue

        if [[ "$TARGET" != "all" && "$TARGET" != "$svc" ]]; then continue; fi

        echo "  $svc.service → /etc/systemd/system/"
        scp $SSH_OPTS "$src" "$RM_USER@$RM_HOST:/etc/systemd/system/$svc.service"
    done

    echo "[deploy] Reloading systemd daemon..."
    ssh $SSH_OPTS "$RM_USER@$RM_HOST" "systemctl daemon-reload 2>/dev/null || true"

    if [[ "$ENABLE" -eq 1 ]]; then
        echo "[deploy] Enabling services for autostart..."
        for svc in lamp genie; do
            if [[ "$TARGET" == "all" || "$TARGET" == "$svc" ]]; then
                ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
                    "systemctl enable '$svc' 2>/dev/null || echo 'enable failed (non-fatal)'"
                echo "  $svc: enabled"
            fi
        done
    fi
fi

echo ""
echo "[deploy] Done. To start immediately:"
echo "  bash scripts/start_lamp.sh"
echo "  bash scripts/start_genie.sh"
[[ "$SERVICES" -eq 0 ]] && echo ""  && \
    echo "  (Re-run with --services to install systemd units)"
