#!/usr/bin/env python3
"""HALTER USB export client (USB ICD v0.1 + v0.2 draft), engineering build.

  list                       list recordings on the device
  export SESSION FILE        export a session to FILE (resumable)
     --stop-after N          stop after N acknowledged chunks (simulates a cut cable)

Each chunk is written to FILE.part and flushed to disk before it is acknowledged;
FILE.part.state holds the resume identity. On completion the SHA-256 is compared
with the device's, FINALIZE is sent, the archive is verified with
tools/halter_archive.py, and only then FILE.part becomes FILE. A finished
export is never treated as permission to delete anything on the device.

Needs pyusb (project venv) and permission to open the device: see
tools/udev/70-halter.rules.
"""
import argparse
import hashlib
import json
import os
import pathlib
import struct
import sys
import zlib

import usb.core
import usb.util

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import halter_archive  # noqa: E402

VID, PID = 0x2FE3, 0x0004
CHUNK = 4096
STATUS = {0x0300: "acquisition active", 0x0301: "unknown archive", 0x0302: "archive changed",
          0x0303: "invalid offset", 0x0304: "transfer mismatch", 0x0305: "reclamation disabled"}


class Device:
    def __init__(self):
        self.dev = usb.core.find(idVendor=VID, idProduct=PID)
        if self.dev is None:
            sys.exit("HALTER device not found (2fe3:0004)")
        cfg = self.dev.get_active_configuration()
        intf = usb.util.find_descriptor(cfg, bInterfaceClass=0xFF)
        if intf is None:
            sys.exit("HALTER export interface not found")
        self.intf = intf.bInterfaceNumber
        usb.util.claim_interface(self.dev, self.intf)
        self.ep_out = usb.util.find_descriptor(intf, custom_match=lambda e: usb.util.endpoint_direction(
            e.bEndpointAddress) == usb.util.ENDPOINT_OUT)
        self.ep_in = usb.util.find_descriptor(intf, custom_match=lambda e: usb.util.endpoint_direction(
            e.bEndpointAddress) == usb.util.ENDPOINT_IN)
        self.seq = 0
        self.buf = b""
        # Drain anything left from an earlier session.
        try:
            while True:
                self.ep_in.read(4160, timeout=50)
        except usb.core.USBTimeoutError:
            pass

    def close(self):
        usb.util.release_interface(self.dev, self.intf)

    def transact(self, ftype, payload=b"", transfer_id=0, timeout=10000):
        self.seq += 1
        hdr = b"HLTR" + struct.pack("<BBBBQIIHH", 1, 0, ftype, 0, transfer_id, self.seq, len(payload), 0, 0)
        hdr += struct.pack("<I", zlib.crc32(hdr))
        self.ep_out.write(hdr + payload + struct.pack("<I", zlib.crc32(payload)), timeout=timeout)
        while True:
            if len(self.buf) >= 32:
                need(self.buf[:4] == b"HLTR", "bad magic from device")
                need(struct.unpack_from("<I", self.buf, 28)[0] == zlib.crc32(self.buf[:28]), "header CRC")
                plen = struct.unpack_from("<I", self.buf, 20)[0]
                if len(self.buf) >= 36 + plen:
                    frame, self.buf = self.buf[:36 + plen], self.buf[36 + plen:]
                    body = frame[32:32 + plen]
                    need(struct.unpack_from("<I", frame, 32 + plen)[0] == zlib.crc32(body), "payload CRC")
                    rtype, _, tid, seq, _, status = struct.unpack_from("<BBQIIH", frame, 6)
                    need(seq == self.seq, f"response sequence {seq} != {self.seq}")
                    return rtype, status, tid, body
            self.buf += bytes(self.ep_in.read(4160, timeout=timeout))


def need(cond, msg):
    if not cond:
        raise RuntimeError(msg)


def cmd_list(d):
    _, st, _, body = d.transact(0x05, struct.pack("<IHH", 0, 15, 0))
    need(st == 0, f"LIST status {st:#06x}")
    count = struct.unpack_from("<H", body, 4)[0]
    print(f"{count} recording(s)")
    for i in range(count):
        e = body[8 + 64 * i:72 + 64 * i]
        sid, start, end, lead, ch, exp = struct.unpack_from("<IIIBBB", e)
        pages, frames, missed = struct.unpack_from("<III", e, 24)
        state = {0: "not exported", 1: "in progress", 2: "VERIFIED"}.get(exp, exp)
        print(f"  session {sid}: {frames} samples, {missed} missed, {pages} pages, export {state}")


def cmd_export(d, session, out, stop_after):
    part, statef = out + ".part", out + ".part.state"
    state = json.load(open(statef)) if os.path.exists(statef) else None
    resume = state is not None and state["session"] == session and os.path.exists(part)
    if resume:
        # Revalidate local resume data: file length must match the acknowledged chunks.
        hv = state["highest_verified"]
        expect_len = (hv + 1) * CHUNK if hv >= 0 else 0
        if os.path.getsize(part) < expect_len:
            print("local partial file shorter than acknowledged chunks: restarting")
            resume = False
    if resume:
        req = struct.pack("<I12x16sQIBBH", session, bytes.fromhex(state["archive_id"]),
                          state["transfer_id"], state["highest_verified"] & 0xFFFFFFFF, 1, 0, 1)
    else:
        req = struct.pack("<I12x16sQIBBH", session, bytes(16), 0, 0xFFFFFFFF, 1, 0, 0)
    _, st, tid, body = d.transact(0x06, req)
    if st == 0x0302:
        print("device says the recording changed: keeping old file as unverified, restarting")
        os.replace(part, part + ".unverified")
        os.remove(statef)
        return cmd_export(d, session, out, stop_after)
    need(st == 0, f"BEGIN_EXPORT refused: {STATUS.get(st, hex(st))}")
    archive_id, tid, total, chunk, chunks, next_chunk = struct.unpack_from("<16sQQIII", body)
    sha = body[48:80].hex()
    print(f"{'resuming' if resume else 'starting'} export of session {session}: {total} bytes, "
          f"{chunks} chunks, next {next_chunk}")
    state = dict(session=session, archive_id=archive_id.hex(), transfer_id=tid, total=total,
                 sha256=sha, highest_verified=next_chunk - 1)
    mode = "r+b" if resume else "wb"
    with open(part, mode) as f:
        acked = 0
        for i in range(next_chunk, chunks):
            rtype, st, _, body = d.transact(0x07, struct.pack("<IIQ", i, 0, i * CHUNK), tid)
            need(rtype == 0x08 and st == 0, f"chunk {i}: status {st:#06x}")
            idx, off, dlen, crc = struct.unpack_from("<IQHI", body)
            data = body[18:18 + dlen]
            need(idx == i and off == i * CHUNK and zlib.crc32(data) == crc, f"chunk {i} check")
            f.seek(off)
            f.write(data)
            f.flush()
            os.fsync(f.fileno())  # durable before acknowledging
            _, st, _, body = d.transact(0x09, struct.pack("<IIQ", i, crc, off), tid)
            need(st == 0, f"ack {i}: status {st:#06x}")
            state["highest_verified"] = i
            json.dump(state, open(statef, "w"))
            acked += 1
            if stop_after is not None and acked >= stop_after:
                print(f"stopping after {acked} chunk(s) (simulated interruption)")
                return 2
        f.truncate(total)
    data = open(part, "rb").read()
    mine = hashlib.sha256(data).hexdigest()
    need(len(data) == total, "length mismatch")
    _, st, _, body = d.transact(0x0B, archive_id + bytes.fromhex(mine) + struct.pack("<Q", total), tid)
    need(st == 0, f"FINALIZE status {st:#06x}")
    if body[0] != 1 or mine != sha:
        print("DIGEST MISMATCH: file kept as unverified")
        return 1
    r = halter_archive.parse(data)
    m = r["manifest"]
    os.replace(part, out)
    os.remove(statef)
    print(f"export verified: {out} ({total} bytes, sha256 {mine})")
    print(f"  {m['page_count']} pages, {m['sample_frames']} samples, {m['missed']} missed, "
          f"{m['invalid_pages']} invalid pages, {len(r['events'])} ring events")
    return 0


CFG_NAMES = {0x0001: "lead_mode", 0x0002: "sample_period_ns", 0x0005: "afe_adcmax", 0x00F0: "config_version"}


def parse_config(body):
    version, count = struct.unpack_from("<IH", body)
    out, pos = {}, 8
    for _ in range(count):
        key, ln = struct.unpack_from("<HB", body, pos)
        out[key] = int.from_bytes(body[pos + 3:pos + 3 + ln], "little")
        pos += 3 + ln
    return version, out


def cmd_config(d, lead, period_ns):
    _, st, _, body = d.transact(0x10, struct.pack("<H", 0))
    need(st == 0, f"GET_CONFIGURATION status {st:#06x}")
    version, cfg = parse_config(body)
    if lead is not None or period_ns is not None:
        entries = b""
        if lead is not None:
            entries += struct.pack("<HBB", 0x0001, 1, lead)
        if period_ns is not None:
            entries += struct.pack("<HBI", 0x0002, 4, period_ns)
        n = (lead is not None) + (period_ns is not None)
        _, st, _, body = d.transact(0x11, struct.pack("<IHH", version, n, 0) + entries)
        if st != 0:
            print(f"SET_CONFIGURATION refused: status {st:#06x}")
            return 1
        version, cfg = parse_config(body)
    for k, v in cfg.items():
        print(f"  {CFG_NAMES.get(k, hex(k))} = {v}" + (f" ({1e9 / v:.2f} SPS)" if k == 2 else ""))
    return 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    e = sub.add_parser("export")
    e.add_argument("session", type=int)
    e.add_argument("file")
    e.add_argument("--stop-after", type=int)
    c = sub.add_parser("config", help="show, or set while stopped (lead mode, sample period)")
    c.add_argument("--lead", type=int)
    c.add_argument("--period-ns", type=int, help="e.g. 3750000 (266.67 SPS), 2500000 (400 SPS)")
    a = ap.parse_args()
    d = Device()
    try:
        _, st, _, body = d.transact(0x01, struct.pack("<BBHI", 1, 0, 0, 4150))
        need(st == 0, "HELLO refused")
        if a.cmd == "list":
            cmd_list(d)
            return 0
        if a.cmd == "config":
            return cmd_config(d, a.lead, a.period_ns)
        return cmd_export(d, a.session, a.file, a.stop_after)
    finally:
        d.close()


if __name__ == "__main__":
    sys.exit(main())
