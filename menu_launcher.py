#!/usr/bin/env python3
"""Minimal launcher for Saturn Menu payload.
Sends gbc_menu.lua to LuaC0re remote loader on port 9026.

Usage:
  python3 menu_launcher.py <PS5_IP>
"""

import os
import socket
import sys
import time

PAYLOAD_PORT = 9026
CHUNK_MARK = "--@CHUNK"
SEND_LIMIT = 500 * 1024

BASE = os.path.dirname(os.path.abspath(__file__))
LUA_FILE = os.path.join(BASE, "gbc_menu.lua")


def split_blocks(text, limit):
    blocks = [b for b in text.split(CHUNK_MARK) if b.strip()]
    if not blocks:
        return []
    sends, current = [], ""
    for block in blocks:
        if len(block) > limit:
            sys.exit("[FAIL] single block too large (%d > %d)" % (len(block), limit))
        if current and len(current) + len(block) > limit:
            sends.append(current)
            current = block
        else:
            current += block
    if current:
        sends.append(current)
    return sends


def main():
    if len(sys.argv) < 2:
        print("Usage: python3 menu_launcher.py <PS5_IP>")
        return 1

    ip = sys.argv[1]
    if not os.path.isfile(LUA_FILE):
        print("[FAIL] %s not found — run `make` first" % LUA_FILE)
        return 1

    with open(LUA_FILE, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()

    sends = split_blocks(text, SEND_LIMIT)
    print("Sending %d block(s) to %s:%d ..." % (len(sends), ip, PAYLOAD_PORT))

    for i, block in enumerate(sends):
        data = block.encode("utf-8")
        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        sock.settimeout(10)
        try:
            sock.connect((ip, PAYLOAD_PORT))
            sock.sendall(data)
            print("  block %d/%d  %d bytes  OK" % (i + 1, len(sends), len(data)))
        except Exception as e:
            print("[FAIL] send block %d: %s" % (i + 1, e))
            return 1
        finally:
            sock.close()
        if i + 1 < len(sends):
            time.sleep(0.3)

    print("Done. Check the PS5 screen for the menu.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
