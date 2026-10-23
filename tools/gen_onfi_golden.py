#!/usr/bin/env python3
"""Golden ONFI parameter page for AS5F38G04SND-08LIN, from datasheet Rev 3.2 Table 11-3.

Writes tests/host/golden/onfi_as5f38g04snd.bin (1024 bytes: 4 identical copies).
Run: python3 tools/gen_onfi_golden.py
"""
import pathlib
import struct


def crc16(data):
    crc = 0x4F4E
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x8005) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


p = bytearray(256)
p[0:4] = b"ONFI"
p[8:10] = bytes([0x06, 0x00])
p[32:44] = b"ALLIANCE    "
p[44:64] = b"AS5F38G04SND-08LIN  "
p[64] = 0x52
p[80:84] = struct.pack("<I", 4096)
p[84:86] = struct.pack("<H", 256)
p[92:96] = struct.pack("<I", 64)
p[96:100] = struct.pack("<I", 4096)
p[100] = 1
p[102] = 1
p[103:105] = struct.pack("<H", 0x50)
p[105:107] = bytes([0x06, 0x04])
p[107] = 1
p[110] = 1
p[112] = 8
p[133:135] = struct.pack("<H", 0x02BC)
p[135:137] = struct.pack("<H", 0x0BB8)
p[137:139] = struct.pack("<H", 0x008C)
p[254:256] = struct.pack("<H", crc16(p[:254]))

out = pathlib.Path(__file__).resolve().parent.parent / "tests" / "host" / "golden"
(out / "onfi_as5f38g04snd.bin").write_bytes(bytes(p) * 4)
print(f"crc16=0x{crc16(p[:254]):04X}")
