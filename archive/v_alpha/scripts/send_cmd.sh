#!/usr/bin/env bash
# send_cmd.sh — Send one or more lamp commands directly from bash via nc.
# Requires lamp to be running on RM2 (port 33334).
# nc (netcat) is confirmed present on RM2's BusyBox.
#
# Usage:
#   bash scripts/send_cmd.sh "clear"
#   bash scripts/send_cmd.sh "pen 700 900 2048" "pen_up"
#   bash scripts/send_cmd.sh "color ff0000" "pen 100 100 2048" "pen_up"
#   bash scripts/send_cmd.sh "erase 700 900 30"
#   bash scripts/send_cmd.sh "refresh"
#   echo "pen 500 500 1024\npen_up" | bash scripts/send_cmd.sh -
#
# With custom host:  RM_IP=192.168.31.55 bash scripts/send_cmd.sh "clear"

set -euo pipefail

RM_HOST="${RM_IP:-10.11.99.1}"
LAMP_PORT=33334

if [[ $# -eq 0 ]]; then
    echo "Usage: send_cmd.sh <command> [command ...]"
    echo "       send_cmd.sh -   (read commands from stdin)"
    echo ""
    echo "Commands:"
    echo "  pen <x> <y> <pressure>       draw point (pressure 0-4095)"
    echo "  pen_up                        end stroke + EPD flush"
    echo "  erase <x> <y> <radius>        erase circle"
    echo "  erase_line <x0> <y0> <x1> <y1> <w>"
    echo "  color <RRGGBB>                set color (hex)"
    echo "  clear                         fill white + full refresh"
    echo "  refresh                       force EPD update"
    echo "  quit                          stop lamp daemon"
    exit 1
fi

if [[ "$1" == "-" ]]; then
    # Pipe mode: read from stdin, send all at once
    printf "%s" "$(cat)" | nc -w 1 "$RM_HOST" "$LAMP_PORT"
else
    # Build newline-delimited command string from all args
    payload=""
    for cmd in "$@"; do
        payload+="${cmd}"$'\n'
    done
    printf "%s" "$payload" | nc -w 1 "$RM_HOST" "$LAMP_PORT"
fi
