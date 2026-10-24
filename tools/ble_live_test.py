#!/usr/bin/env python3
"""BLE bench test for the HALTER engineering firmware (BLE ICD v0.3 draft).

Connects to "HALTER", reads capabilities and status, subscribes to the live
stream, and checks every frame: header, packet sequence, sample-index
continuity (gaps only where flagged), and each sample against the firmware's
engineering test signal. Requires bleak (project venv: build/venv).

Usage: build/venv/bin/python tools/ble_live_test.py [seconds]

Setup (once): python3 -m venv build/venv && build/venv/bin/pip install bleak
Pairing: HALTER requires an encrypted link (Just Works). The PC must accept the
pairing: either confirm the desktop dialog, or run a temporary agent in another
terminal:  bluetoothctl  then  agent off / agent NoInputNoOutput / default-agent,
and answer "yes" to "Accept pairing".
"""
import asyncio
import struct
import sys
import time

from bleak import BleakClient, BleakScanner


async def forget(address):
    """HALTER does not store bonds yet (engineering build): drop the PC's old bond so
    reconnecting does not fail with a missing-key authentication error. Uses BlueZ
    D-Bus directly (a bluetoothctl subprocess would replace the pairing agent)."""
    from dbus_fast import BusType
    from dbus_fast.aio import MessageBus

    bus = await MessageBus(bus_type=BusType.SYSTEM).connect()
    try:
        path = "/org/bluez/hci0/dev_" + address.replace(":", "_")
        intro = await bus.introspect("org.bluez", "/org/bluez/hci0")
        adapter = bus.get_proxy_object("org.bluez", "/org/bluez/hci0", intro)
        await adapter.get_interface("org.bluez.Adapter1").call_remove_device(path)
    except Exception:
        pass  # not known to BlueZ: nothing to forget
    finally:
        bus.disconnect()


def uuid(n):
    return f"6f3a{n:04x}-8d7b-4c21-a5e2-3b7f00000000"


CMD, RES, LIVE, STATUS, CAPS = uuid(2), uuid(3), uuid(4), uuid(5), uuid(7)
SINE64 = [0, 1138, 2266, 3375, 4455, 5496, 6489, 7426, 8297, 9096, 9815, 10446, 10984, 11423,
          11760, 11991, 12116, 12133, 12042, 11846, 11546, 11146, 10650, 10063, 9392, 8644, 7826,
          6948, 6020, 5051, 4052, 3034, 2007, 984, -26, -1030, -2024, -3001, -3954, -4874, -5754,
          -6586, -7364, -8079, -8726, -9298, -9790, -10197, -10514, -10739, -10869, -10903,
          -10841, -10684, -10432, -10088, -9656, -9137, -8536, -7858, -7106, -6286, -5404, -4466]


def expected(n):
    return SINE64[(n * 64 * 3 // 800) % 64]


def raw24(b):
    v = b[0] | (b[1] << 8) | (b[2] << 16)
    return v - (1 << 24) if v & 0x800000 else v


class Check:
    def __init__(self):
        self.fail = 0

    def __call__(self, cond, what):
        if not cond:
            self.fail += 1
            print("FAIL:", what)


async def main(seconds):
    check = Check()
    print("scanning for HALTER ...")
    dev = await BleakScanner.find_device_by_name("HALTER", timeout=15)
    if dev is not None:
        await forget(dev.address)
        dev = await BleakScanner.find_device_by_name("HALTER", timeout=15)
    if dev is None:
        print("FAIL: HALTER not found")
        return 1
    print("found", dev.address)
    async with BleakClient(dev) as client:
        print("connected, MTU", client.mtu_size)
        caps = await client.read_gatt_char(CAPS)  # encrypted: triggers pairing
        print("capabilities", caps.hex())
        check(len(caps) == 20 and caps[0] == 1 and caps[1] == 20 and caps[2] == 1, "caps header")
        period_us = struct.unpack_from("<H", caps, 12)[0]
        check(period_us == 3750, f"sample_period_us {period_us}")
        status = await client.read_gatt_char(STATUS)
        check(len(status) == 72 and status[0] == 1 and status[1] == 72, "status header")

        results = asyncio.Queue()
        frames = []

        def on_result(_, data):
            results.put_nowait(bytes(data))

        def on_live(_, data):
            frames.append((time.monotonic(), bytes(data)))

        await client.start_notify(RES, on_result)
        await client.start_notify(LIVE, on_live)

        # Unknown opcode must get an explicit error result.
        await client.write_gatt_char(CMD, struct.pack("<BBHIH", 1, 0, 0x7777, 1, 0), response=True)
        r = await asyncio.wait_for(results.get(), 5)
        check(struct.unpack_from("<H", r, 8)[0] == 0x0102, "unknown opcode -> ERR_UNKNOWN_OPCODE")

        sub = struct.pack("<BBHIH", 1, 0, 0x0003, 2, 4) + bytes([1, 0, 0, 0])
        await client.write_gatt_char(CMD, sub, response=True)
        r = await asyncio.wait_for(results.get(), 5)
        op, req, res, plen = struct.unpack_from("<HIHH", r, 2)
        check(op == 3 and req == 2 and res == 0 and plen == 16, f"subscribe result {r.hex()}")
        stream_id, nframes = struct.unpack_from("<IB", r, 12)
        print(f"stream {stream_id}, {nframes} frames/notification")

        await asyncio.sleep(seconds)
        await client.write_gatt_char(CMD, struct.pack("<BBHIH", 1, 0, 0x0004, 3, 0), response=True)
        await asyncio.sleep(0.5)

    # Analyse the stream.
    next_seq, next_index, samples, gaps, missing = None, None, 0, 0, 0
    for _, f in frames:
        ver, typ, flags, sid, seq, first, count, ch, fmt = struct.unpack_from("<BBHIIQBBB", f, 0)
        check(ver == 1 and typ == 1 and fmt == 1 and ch == 1, "frame header")
        check(sid == stream_id, "stream id")
        check(len(f) == 23 + count * 3, "frame length")
        if next_seq is not None:
            check(seq == next_seq, f"packet_sequence {seq} expected {next_seq}")
            if first != next_index:
                check(flags & 1, f"index jump {next_index}->{first} without gap flag")
                gaps += 1
                missing += first - next_index
        next_seq, next_index = seq + 1, first + count
        for k in range(count):
            v = raw24(f[23 + 3 * k:26 + 3 * k])
            check(v == expected(first + k), f"sample {first + k}: {v} != {expected(first + k)}")
        samples += count
    if len(frames) > 1:
        dur = frames[-1][0] - frames[0][0]
        print(f"{len(frames)} frames, {samples} samples in {dur:.1f} s = {samples / dur:.1f} SPS "
              f"(nominal 266.67), {gaps} flagged gaps, {missing} samples not delivered")
    check(len(frames) > 10, "received live frames")
    print("BLE live test:", "PASS" if check.fail == 0 else f"FAIL ({check.fail})")
    return 0 if check.fail == 0 else 1


if __name__ == "__main__":
    sys.exit(asyncio.run(main(float(sys.argv[1]) if len(sys.argv) > 1 else 30)))
