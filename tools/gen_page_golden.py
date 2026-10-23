#!/usr/bin/env python3
"""Generate golden NAND page vectors (layout v1) independently of the C code.

Uses only struct and zlib.crc32 (CRC-32/IEEE). Output: tests/host/golden/*.bin.
Run: python3 tools/gen_page_golden.py
"""
import pathlib
import struct
import zlib

PAGE = 4096
TRAILER = 4088


def raw24(v):
    assert -(1 << 23) <= v < (1 << 23)
    return (v & 0xFFFFFF).to_bytes(3, "little")


def page(ptype, mode, status, battery, flash, seq, count, session, epoch_s, epoch_ms,
         events, f24_29, missed, samples):
    p = bytearray(b"\xff" * PAGE)
    hdr = struct.pack("<2sBBBBBBHHIIHBB", b"HP", 1, ptype, mode, status, battery, flash,
                      seq, count, session, epoch_s, epoch_ms, len(events), 0)
    hdr += f24_29 + struct.pack("<H", missed)
    assert len(hdr) == 32
    p[0:32] = hdr
    body = b"".join(raw24(s) for s in samples)
    p[32:32 + len(body)] = body
    ev = b"".join(struct.pack("<HHI", *e) for e in events)
    p[TRAILER - len(ev):TRAILER] = ev
    p[TRAILER:TRAILER + 4] = b"HC" + struct.pack("<H", seq)
    p[4092:4096] = struct.pack("<I", zlib.crc32(bytes(p[:4092])))
    return bytes(p)


VECTORS = {
    # One lead, 5 frames incl. RAW24 extremes, a 3-sample gap and a lead-off event.
    "page_ecg_1lead.bin": page(
        1, 0x11, 0x19, 87, 99, 0x1234, 5, 0xA1B2C3D4, 0x6A2F1E00, 250,
        [(0x0204, 2, 3), (0x0201, 4, 0x01)],
        struct.pack("<hhh", -100, 200, -16384), 3,
        [0, 1, -1, 8388607, -8388608]),
    # Three lead, 2 frames, no events.
    "page_ecg_3lead.bin": page(
        1, 0x12, 0x10, 50, 100, 0x0001, 2, 7, 1, 0, [],
        struct.pack("<hhh", 0, 0, 0), 0,
        [1, -2, 3, -4194304, 4194303, 0]),
    # Event page: wrapping sequence, unknown battery/flash, invalid time.
    "page_event.bin": page(
        2, 0x00, 0x10, 255, 255, 0xFFFF, 0, 0, 0, 0,
        [(0x0801, 0, 0x00010000), (0x0802, 0, 0x4), (0x0701, 10, 0xA1B2C3D4)],
        struct.pack("<IH", 0x01020304, 0), 0, []),
}

if __name__ == "__main__":
    out = pathlib.Path(__file__).resolve().parent.parent / "tests" / "host" / "golden"
    out.mkdir(parents=True, exist_ok=True)
    for name, data in VECTORS.items():
        (out / name).write_bytes(data)
        print(f"{name}: crc32=0x{struct.unpack('<I', data[4092:])[0]:08X}")
