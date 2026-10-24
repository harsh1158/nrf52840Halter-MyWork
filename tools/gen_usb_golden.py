#!/usr/bin/env python3
"""Golden USB frames (USB ICD v0.1 s3) built with struct + zlib.crc32 only.
Output: tests/host/golden/usb_*.bin. Run: python3 tools/gen_usb_golden.py"""
import pathlib
import struct
import zlib


def frame(ftype, transfer_id, seq, status, payload):
    hdr = b"HLTR" + struct.pack("<BBBBQIIHH", 1, 0, ftype, 0, transfer_id, seq, len(payload), status, 0)
    hdr += struct.pack("<I", zlib.crc32(hdr))
    return hdr + payload + struct.pack("<I", zlib.crc32(payload))


out = pathlib.Path(__file__).resolve().parent.parent / "tests" / "host" / "golden"
hello = frame(0x01, 0, 1, 0, struct.pack("<BBHI", 1, 0, 0, 4150))
resp = frame(0x81, 0, 1, 0, struct.pack("<BBHIHHI", 1, 0, 0, 4150, 1024, 4096, 1))
empty = frame(0x0C, 0x1122334455667788, 9, 0, b"")
(out / "usb_hello.bin").write_bytes(hello)
(out / "usb_hello_resp.bin").write_bytes(resp)
(out / "usb_cancel_empty.bin").write_bytes(empty)
print(len(hello), len(resp), len(empty))
