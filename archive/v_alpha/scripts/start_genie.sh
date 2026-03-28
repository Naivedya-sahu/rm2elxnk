#!/usr/bin/env bash
# start_genie.sh — Start genie gesture daemon on RM2.
#
# Usage:
#   bash scripts/start_genie.sh          # start in background
#   bash scripts/start_genie.sh --fg     # foreground (SSH stays open)
#   bash scripts/start_genie.sh --stop   # stop running genie
#   bash scripts/start_genie.sh --status # check status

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
        echo "[genie] Stopping..."
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
            "pkill -x genie 2>/dev/null || true; sleep 0.3; pkill -9 -x genie 2>/dev/null || true; rm -f /tmp/genie.pid"
        echo "[genie] Stopped."
        ;;

    status)
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" "
            if pgrep -x genie >/dev/null 2>&1; then
                echo 'genie: RUNNING'
                cat /tmp/genie.pid 2>/dev/null && true
            else
                echo 'genie: NOT running'
            fi
            # Port 33335 = 0x8237 in /proc/net/tcp hex format
            grep -qi '8237' /proc/net/tcp /proc/net/tcp6 2>/dev/null \
                && echo 'port 33335: LISTENING' || echo 'port 33335: closed'
        "
        ;;

    fg)
        echo "[genie] Starting in foreground..."
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" \
            "pkill -x genie 2>/dev/null || true; sleep 0.3; $RM_BIN/genie"
        ;;

    bg)
        echo "[genie] Starting in background on RM2..."
        ssh $SSH_OPTS "$RM_USER@$RM_HOST" "
            pkill -x genie 2>/dev/null || true
            sleep 0.3
            nohup $RM_BIN/genie > /tmp/genie.log 2>&1 &
            sleep 0.5
            if pgrep -x genie >/dev/null; then
                echo 'genie started (PID: '\"$(cat /tmp/genie.pid 2>/dev/null || echo '?')\"')'
                echo 'log: /tmp/genie.log'
            else
                echo 'ERROR: genie failed to start. Check /tmp/genie.log'
                cat /tmp/genie.log 2>/dev/null || true
                exit 1
            fi
        "
        ;;
esac
