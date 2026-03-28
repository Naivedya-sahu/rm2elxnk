#!/usr/bin/env bash
# uninstall.sh — Kill daemons, remove binaries and services from RM2.
# Safe to run multiple times (idempotent).
#
# Usage:
#   bash scripts/uninstall.sh              # full cleanup
#   bash scripts/uninstall.sh --dry-run    # show what would happen
#   bash scripts/uninstall.sh --kill-only  # stop processes, leave files
#   bash scripts/uninstall.sh --files-only # remove files, don't kill

set -euo pipefail

RM_HOST="${RM_IP:-10.11.99.1}"
RM_USER="${RM_USER:-root}"
SSH_OPTS="-o StrictHostKeyChecking=no -o ConnectTimeout=5"

DRY=0; KILL_ONLY=0; FILES_ONLY=0
for arg in "$@"; do
    case "$arg" in
        --dry-run)   DRY=1        ;;
        --kill-only) KILL_ONLY=1  ;;
        --files-only) FILES_ONLY=1 ;;
    esac
done

[[ "$DRY" -eq 1 ]] && echo "[uninstall] DRY RUN"

rm_ssh() {
    # Helper: run a remote command, or just echo it in dry-run mode
    if [[ "$DRY" -eq 1 ]]; then
        echo "  [would run] $*"
    else
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" "$@"
    fi
}

echo "[uninstall] Checking connectivity..."
if ! ssh $SSH_OPTS "$RM_USER@$RM_HOST" "echo ok" &>/dev/null; then
    echo "ERROR: Cannot reach RM2 at $RM_HOST"; exit 1
fi

# ── Kill processes ────────────────────────────────────────────────────────────
if [[ "$FILES_ONLY" -eq 0 ]]; then
    echo ""
    echo "[uninstall] Stopping daemons..."
    for proc in lamp genie; do
        running=$(ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
            "pgrep -x '$proc' >/dev/null 2>&1 && echo yes || echo no")
        if [[ "$running" == "yes" ]]; then
            echo "  [kill] $proc"
            rm_ssh "pkill -x '$proc' 2>/dev/null; sleep 0.3; pkill -9 -x '$proc' 2>/dev/null || true"
        else
            echo "  [skip] $proc — not running"
        fi
    done
fi

[[ "$KILL_ONLY" -eq 1 ]] && { echo ""; echo "[uninstall] Kill-only — done."; exit 0; }

# ── Disable systemd services ──────────────────────────────────────────────────
echo ""
echo "[uninstall] Disabling systemd services..."
for svc in lamp genie; do
    exists=$(ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
        "[ -f '/etc/systemd/system/$svc.service' ] && echo yes || echo no")
    if [[ "$exists" == "yes" ]]; then
        echo "  [disable] $svc.service"
        rm_ssh "systemctl disable '$svc' 2>/dev/null || true"
        rm_ssh "rm -f '/etc/systemd/system/$svc.service'"
    else
        echo "  [skip] $svc.service — not installed"
    fi
done
rm_ssh "systemctl daemon-reload 2>/dev/null || true"

# ── Remove binaries ───────────────────────────────────────────────────────────
echo ""
echo "[uninstall] Removing binaries..."
for bin in /opt/bin/lamp /opt/bin/genie; do
    exists=$(ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
        "[ -f '$bin' ] && echo yes || echo no")
    if [[ "$exists" == "yes" ]]; then
        echo "  [rm] $bin"
        rm_ssh "rm -f '$bin'"
    else
        echo "  [--] $bin not present"
    fi
done

# Clean up /opt/bin if now empty
rm_ssh "rmdir /opt/bin 2>/dev/null || true"

# ── Remove temp/log files ─────────────────────────────────────────────────────
echo ""
echo "[uninstall] Removing logs and PID files..."
for f in /tmp/lamp.log /tmp/lamp.pid /tmp/genie.log /tmp/genie.pid; do
    exists=$(ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
        "[ -f '$f' ] && echo yes || echo no")
    if [[ "$exists" == "yes" ]]; then
        echo "  [rm] $f"
        rm_ssh "rm -f '$f'"
    fi
done

# ── Verify ports are clear ───────────────────────────────────────────────────
echo ""
echo "[uninstall] Checking ports..."
ssh $SSH_OPTS "$RM_USER@$RM_HOST" "
    for port in 33334 33335; do
        hex=\$(printf '%04X' \$port)
        if grep -qi \"\$hex\" /proc/net/tcp /proc/net/tcp6 2>/dev/null; then
            echo '  WARNING: port '\$port' still has a listener!'
        else
            echo '  port '\$port': clear'
        fi
    done
"

echo ""
echo "[uninstall] Done. RM2 is clean."
