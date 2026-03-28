#!/usr/bin/env python3
"""
penflow_client.py — connects to penflow-server on the RM2 and receives stroke JSON.

Usage:
    python penflow_client.py                  # default 10.11.99.1:2222
    python penflow_client.py 192.168.1.50     # custom host
    python penflow_client.py 10.11.99.1 2222  # custom host + port

Prints each received object to stdout as a JSON line.
Import StrokeClient for use in other scripts (viz, recognition, etc).
"""

import socket
import json
import sys
import time

HOST_DEFAULT = "10.11.99.1"
PORT_DEFAULT = 2222
RECONNECT_DELAY = 2.0  # seconds between reconnect attempts


class StrokeClient:
    """
    Connects to the penflow-server and yields stroke/lift dicts.

    Each yielded dict is one of:
        {"type": "stroke", "tool": "pen", "pts": [[x, y, p], ...]}
        {"type": "lift",   "tool": "pen"}

    Coordinates: display pixels (0-1403 x, 0-1871 y), pressure 0-4095.
    """

    def __init__(self, host=HOST_DEFAULT, port=PORT_DEFAULT):
        self.host = host
        self.port = port
        self._sock = None
        self._file = None

    def connect(self):
        self._sock = socket.create_connection((self.host, self.port))
        self._sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._file = self._sock.makefile("r")
        print(f"[penflow] connected to {self.host}:{self.port}", file=sys.stderr)

    def disconnect(self):
        if self._sock:
            try:
                self._sock.close()
            except OSError:
                pass
        self._sock = None
        self._file = None

    def events(self):
        """
        Generator: yields parsed dicts from the server.
        Raises ConnectionError on disconnect.
        """
        if self._file is None:
            raise ConnectionError("not connected — call connect() first")
        for line in self._file:
            line = line.strip()
            if not line:
                continue
            yield json.loads(line)
        raise ConnectionError("server closed connection")

    def events_forever(self, on_connect=None, on_disconnect=None):
        """
        Generator: reconnects automatically. Yields dicts indefinitely.
        Calls on_connect() / on_disconnect() callbacks if provided.
        """
        while True:
            try:
                self.connect()
                if on_connect:
                    on_connect()
                yield from self.events()
            except (ConnectionError, OSError, json.JSONDecodeError) as e:
                print(f"[penflow] disconnected: {e}", file=sys.stderr)
                self.disconnect()
                if on_disconnect:
                    on_disconnect()
                time.sleep(RECONNECT_DELAY)
                print(f"[penflow] reconnecting...", file=sys.stderr)


# ── standalone usage ──────────────────────────────────────────────────────────

if __name__ == "__main__":
    host = sys.argv[1] if len(sys.argv) > 1 else HOST_DEFAULT
    port = int(sys.argv[2]) if len(sys.argv) > 2 else PORT_DEFAULT

    client = StrokeClient(host, port)

    print(f"[penflow] listening on {host}:{port}  (Ctrl+C to stop)")

    for event in client.events_forever():
        if event["type"] == "stroke":
            pts = event["pts"]
            avg_p = sum(p for x, y, p in pts) // len(pts) if pts else 0
            print(f"stroke  {len(pts):4d} pts  avg_pressure={avg_p:4d}  "
                  f"start=({pts[0][0]},{pts[0][1]})  end=({pts[-1][0]},{pts[-1][1]})")
        elif event["type"] == "lift":
            print("lift")
        elif event["type"] == "raw":
            print(f"raw  x={event['x']:4d}  y={event['y']:4d}  p={event['p']:4d}")
