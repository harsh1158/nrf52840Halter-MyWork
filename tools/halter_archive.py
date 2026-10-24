#!/usr/bin/env python3
"""Parse and verify a HALTER USB export archive (USB ICD v0.2 draft s4, D-9).

Checks: header magic/version/size/CRC, four sections in order with lengths,
item counts and CRC-32, every page-record length, trailer and total length.
Prints the SHA-256 and a manifest summary; --csv writes samples with timestamps
(t = page epoch + (k + missed before k) x sample period). Exit 1 on any error.

Usage: python3 tools/halter_archive.py ARCHIVE [--expect-sha HEX] [--csv OUT.csv]
"""
import argparse
import hashlib
import struct
import sys
import zlib

SECTION_NAMES = {1: "MANIFEST", 2: "ECG_PAGES", 3: "GAPS", 4: "EVENTS"}


class ArchiveError(Exception):
    pass


def need(cond, msg):
    if not cond:
        raise ArchiveError(msg)


def raw24(b, i):
    v = b[i] | (b[i + 1] << 8) | (b[i + 2] << 16)
    return v - (1 << 24) if v & 0x800000 else v


def parse(data):
    need(len(data) >= 80, "file too short")
    need(data[0:4] == b"HLAR", "bad archive magic")
    major, minor, hsize = struct.unpack_from("<BBH", data, 4)
    need(major == 1 and hsize == 64, f"unsupported version {major}.{minor} / header {hsize}")
    need(struct.unpack_from("<I", data, 60)[0] == zlib.crc32(data[:60]), "header CRC mismatch")
    uid, session = struct.unpack_from("<QI", data, 8)
    count = struct.unpack_from("<H", data, 48)[0]
    need(count == 4, f"section_count {count}")
    off = 64
    out = {"device_uid": uid, "session": session, "archive_id": data[24:40].hex()}
    sections = {}
    for expect in (1, 2, 3, 4):
        stype, flags, length, items, crc = struct.unpack_from("<HHIII", data, off)
        need(stype == expect, f"section {expect} expected, found {stype}")
        body = data[off + 16:off + 16 + length]
        need(len(body) == length, f"{SECTION_NAMES[stype]} truncated")
        need(zlib.crc32(body) == crc, f"{SECTION_NAMES[stype]} CRC mismatch")
        sections[stype] = (body, items)
        off += 16 + length
    need(data[off:off + 4] == b"HLAE", "bad trailer magic")
    tcount, total = struct.unpack_from("<IQ", data, off + 4)
    need(tcount == 4 and total == len(data) == off + 16, "trailer length mismatch")

    body, items = sections[1]
    need(items == 1 and len(body) == 40, "manifest size")
    m = struct.unpack_from("<IIIBB3sBHIIIIHH", body)
    out["manifest"] = dict(zip(["session", "start_epoch", "end_epoch", "lead_mode", "channels",
                                "channel_order", "encoding", "sample_period_us", "page_count",
                                "sample_frames", "missed", "invalid_pages", "first_block",
                                "last_block"], m))
    man = out["manifest"]
    need(man["session"] == session, "manifest session differs from header")

    body, items = sections[2]
    pages, p = [], 0
    while p < len(body):
        (addr, seq, mode, status, batt, flash, nev, flags, sess, epoch, ms, count, missed, ax, ay,
         az) = struct.unpack_from("<IHBBBBBBIIHHHhhh", body, p)
        ch = {1: 1, 2: 3}.get(mode & 3)
        need(ch is not None and (mode >> 4) == 1, f"page record at {p}: mode {mode:#x}")
        n = 36 + count * 3 * ch + nev * 8
        need(p + n <= len(body), f"page record at {p} overruns section")
        samples = [raw24(body, p + 36 + 3 * k) for k in range(count * ch)]
        events = [struct.unpack_from("<HHI", body, p + 36 + count * 3 * ch + 8 * e) for e in range(nev)]
        need(sum(d for c, t, d in events if c == 0x0204) == missed, f"page {seq}: gap sum != missed")
        pages.append(dict(addr=addr, seq=seq, session=sess, epoch=epoch, ms=ms, count=count,
                          missed=missed, samples=samples, events=events, ecc_corrected=flags & 1))
        p += n
    need(len(pages) == items == man["page_count"], "page count mismatch")
    need(sum(x["count"] for x in pages) == man["sample_frames"], "sample_frames mismatch")
    need(sum(x["missed"] for x in pages) == man["missed"], "missed mismatch")
    out["pages"] = pages

    body, items = sections[3]
    need(len(body) == 8 * items == 8 * man["invalid_pages"], "gaps section size")
    out["gaps"] = [struct.unpack_from("<IBBH", body, 8 * i) for i in range(items)]
    body, items = sections[4]
    need(len(body) == 16 * items, "events section size")
    out["events"] = [struct.unpack_from("<IIHHI", body, 16 * i) for i in range(items)]
    out["sha256"] = hashlib.sha256(data).hexdigest()
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("archive")
    ap.add_argument("--expect-sha")
    ap.add_argument("--csv")
    a = ap.parse_args()
    data = open(a.archive, "rb").read()
    try:
        r = parse(data)
    except ArchiveError as e:
        print("INVALID:", e)
        return 1
    m = r["manifest"]
    print(f"archive OK: session {r['session']}, {m['page_count']} pages, {m['sample_frames']} samples, "
          f"{m['missed']} missed, {m['invalid_pages']} invalid pages, {len(r['events'])} ring events, "
          f"period {m['sample_period_us']} us")
    print("sha256", r["sha256"])
    if a.expect_sha and a.expect_sha.lower() != r["sha256"]:
        print("SHA-256 MISMATCH, expected", a.expect_sha)
        return 1
    if a.csv:
        with open(a.csv, "w") as f:
            f.write("utc_seconds,page_sequence,frame,value\n")
            per = m["sample_period_us"] / 1e6
            for pg in r["pages"]:
                base = pg["epoch"] + pg["ms"] / 1000
                for k, v in enumerate(pg["samples"]):
                    gaps = sum(d for c, t, d in pg["events"] if c == 0x0204 and t <= k)
                    f.write(f"{base + (k + gaps) * per:.6f},{pg['seq']},{k},{v}\n")
        print("wrote", a.csv)
    return 0


if __name__ == "__main__":
    sys.exit(main())
