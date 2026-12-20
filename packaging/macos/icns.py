#!/usr/bin/env python3
"""Packs the PNGs of an iconset into an .icns file, without iconutil.

Newer macOS runners have an iconutil that refuses sets it accepted before ("Failed to generate ICNS").
An .icns is only a header and one block per size, each holding a PNG as it is, so it is written here.

    icns.py ctrlBOARD.iconset ctrlBOARD.icns
"""
import struct
import sys
from pathlib import Path

# The type of each block, by the file name iconutil expects in an iconset.
TYPES = [
    ("icon_16x16.png", b"icp4"),
    ("icon_16x16@2x.png", b"ic11"),
    ("icon_32x32.png", b"icp5"),
    ("icon_32x32@2x.png", b"ic12"),
    ("icon_128x128.png", b"ic07"),
    ("icon_128x128@2x.png", b"ic13"),
    ("icon_256x256.png", b"ic08"),
    ("icon_256x256@2x.png", b"ic14"),
    ("icon_512x512.png", b"ic09"),
    ("icon_512x512@2x.png", b"ic10"),
]


def pack(iconset: Path) -> bytes:
    blocks = b""
    for name, kind in TYPES:
        file = iconset / name
        if not file.exists():
            continue
        data = file.read_bytes()
        if not data.startswith(b"\x89PNG\r\n\x1a\n"):
            raise SystemExit(f"{file} is not a PNG")
        blocks += kind + struct.pack(">I", len(data) + 8) + data
    if not blocks:
        raise SystemExit(f"no icons in {iconset}")
    return b"icns" + struct.pack(">I", len(blocks) + 8) + blocks


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    target = Path(sys.argv[2])
    target.parent.mkdir(parents=True, exist_ok=True)   # the bundle may have no Resources yet
    target.write_bytes(pack(Path(sys.argv[1])))
