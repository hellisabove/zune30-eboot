#!/usr/bin/env python3
"""
wifi_receive.py - receive Zune 30 helper dumps over WiFi.

The helper's optional USE_WIFI_EXFIL mode connects to this listener and
sends framed messages:

    "Z30W" | type(1) | name_len(1) | data_len(4 LE) | name | data | sum32(4 LE)

Usage:
    python3 src/tools/wifi_receive.py --out zune-wifi-dump
    python3 src/tools/wifi_receive.py --port 5555 --out /tmp/zune-dump

Then set in the helper:

    #define USE_WIFI_EXFIL 1
    #define WIFI_EXFIL_HOST "192.168.1.100"   # this host
    #define WIFI_EXFIL_PORT 5555

The Zune must already be associated with the same network.  The helper
sends the files in clear text; use a trusted network.
"""

from __future__ import annotations

import argparse
import hashlib
import socket
import struct
import sys
from pathlib import Path

MAGIC = b"Z30W"
TYPE_NAMES = {
    1: "log",
    2: "eboot",
    3: "nor",
    4: "iim",
    5: "regs",
    6: "other",
}
MAX_NAME = 255
MAX_DATA = 16 * 1024 * 1024  # a full 2 MiB NOR dump is well below this


def recv_exact(conn: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("connection closed")
        buf.extend(chunk)
    return bytes(buf)


def safe_name(name: str) -> str:
    # Never let a remote name escape the output directory.
    return Path(name.replace("\\", "/")).name or "unnamed.bin"


def handle_connection(conn: socket.socket, addr, out_dir: Path,
                      expect_sha256: str | None) -> None:
    print(f"[+] connection from {addr[0]}:{addr[1]}")
    count = 0
    while True:
        try:
            hdr = recv_exact(conn, 10)
        except ConnectionError:
            break
        if hdr[:4] != MAGIC:
            print(f"[-] bad magic {hdr[:4]!r}; stopping", file=sys.stderr)
            break
        typ = hdr[4]
        name_len = hdr[5]
        data_len = struct.unpack_from("<I", hdr, 6)[0]
        if name_len > MAX_NAME or data_len > MAX_DATA:
            print(f"[-] unreasonable frame name={name_len} data={data_len}",
                  file=sys.stderr)
            break
        name_raw = recv_exact(conn, name_len)
        name = safe_name(name_raw.decode("ascii", "replace"))
        try:
            data = recv_exact(conn, data_len)
            checksum = struct.unpack("<I", recv_exact(conn, 4))[0]
        except ConnectionError:
            print(f"[-] connection lost during {name}", file=sys.stderr)
            break

        calc = sum(data) & 0xFFFFFFFF
        out = out_dir / name
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(data)
        count += 1

        kind = TYPE_NAMES.get(typ, f"type{typ}")
        digest = hashlib.sha256(data).hexdigest()
        status = "OK" if calc == checksum else "CHECKSUM MISMATCH"
        print(f"  [{kind}] {name}: {data_len} bytes, "
              f"sum=0x{calc:08X} ({status})")
        print(f"         sha256 {digest}")

        if expect_sha256 and name == "eboot-dump.bin":
            if digest.lower() == expect_sha256.lower():
                print("         [ok] eboot-dump.bin matches expected SHA-256")
            else:
                print("         [!] eboot-dump.bin DOES NOT match expected "
                      "SHA-256", file=sys.stderr)

    print(f"[+] connection done; {count} file(s) written to {out_dir}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="0.0.0.0",
                    help="listen address (default: all interfaces)")
    ap.add_argument("--port", type=int, default=5555)
    ap.add_argument("--out", type=Path, default=Path("zune-wifi-dump"))
    ap.add_argument("--once", action="store_true",
                    help="exit after the first connection")
    ap.add_argument("--expect-eboot-sha256", default=None,
                    help="expected SHA-256 of eboot-dump.bin")
    args = ap.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)

    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((args.host, args.port))
    s.listen(1)
    print(f"[*] listening on {args.host}:{args.port}; "
          f"writing to {args.out}")
    print("[*] set USE_WIFI_EXFIL=1 and WIFI_EXFIL_HOST to this host's "
          "LAN address")

    try:
        while True:
            conn, addr = s.accept()
            with conn:
                handle_connection(conn, addr, args.out,
                                  args.expect_eboot_sha256)
            if args.once:
                break
    except KeyboardInterrupt:
        print("\n[*] stopped")
    finally:
        s.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
