#!/usr/bin/env bash
# start_lamp.sh — Start lamp daemon on RM2 (or restart if already running).
# Triggered from Windows after deploy.
#
# Usage:
#   bash scripts/start_lamp.sh          # start in background (nohup)
#   bash scripts/start_lamp.sh --fg     # start in foreground (SSH stays open)
#   bash scripts/start_lamp.sh --stop   # stop running lamp
#   bash scripts/start_lamp.sh --status # check if running + which port

set -euo pipefail

RM_HOST="${RM_IP:-10.11.99.1}"
RM_USER="${RM_USER:-root}"
SSH_OPTS="-o StrictHostKeyChecking=no -o ConnectTimeout=5"
RM_BIN="/opt/bin"

MODE="bg"
for arg in "$@"; do
    case "$arg" in
        --fg)     MODE="fg"     ;;
        --stop)   MODE="stop"   ;;
        --status) MODE="status" ;;
    esac
done

case "$MODE" in
    stop)
        echo "[lamp] Stopping..."
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
            "pkill -x lamp 2>/dev/null || true; sleep 0.3; pkill -9 -x lamp 2>/dev/null || true; rm -f /tmp/lamp.pid"
        echo "[lamp] Stopped."
        ;;

    status)
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" "
            if pgrep -x lamp >/dev/null 2>&1; then
                echo 'lamp: RUNNING'
                cat /tmp/lamp.pid 2>/dev/null && true
            else
                echo 'lamp: NOT running'
            fi
            # Port 33334 = 0x8236 in /proc/net/tcp hex format
            grep -qi '8236' /proc/net/tcp /proc/net/tcp6 2>/dev/null \
                && echo 'port 33334: LISTENING' || echo 'port 33334: closed'
        "
        ;;

    fg)
        echo "[lamp] Starting in foreground (Ctrl-C to stop)..."
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
            "pkill -x lamp 2>/dev/null || true; sleep 0.3; $RM_BIN/lamp"
        ;;

    bg)
        echo "[lamp] Starting in background on RM2..."
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" "
            pkill -x lamp 2>/dev/null || true
            sleep 0.3
            nohup $RM_BIN/lamp > /tmp/lamp.log 2>&1 &
            sleep 0.5
            if pgrep -x lamp >/dev/null; then
                echo 'lamp started (PID: '\"$(cat /tmp/lamp.pid 2>/dev/null || echo '?')\"')'
                echo 'log: /tmp/lamp.log'
            else
                echo 'ERROR: lamp failed to start. Check /tmp/lamp.log'
                cat /tmp/lamp.log 2>/dev/null || true
                exit 1
            fi
        "
        ;;
esac
