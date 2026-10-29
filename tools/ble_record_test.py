#!/usr/bin/env python3
"""BLE recording-flow bench test for the HALTER engineering firmware.

  flow    : START without time is refused; SET_TIME; START; live data while
            recording; PAUSE; RESUME (new segment); STOP; START again refused.
  start   : SET_TIME and START, then leave the device recording (for a reset test).
  rate    : configuration: SET sample period 2.5 ms (400 SPS) while stopped, record
            20 s, SET refused while recording, STOP, sample count matches 400 SPS.
            Needs a READY device; restore with tools/usb_export.py config --period-ns 3750000.
  after   : after a board reset during recording: no automatic resume (time invalid),
            RESUME refused until SET_TIME, then RESUME accepted as a new segment; STOP.

Pairing: see tools/ble_live_test.py header. Usage:
  build/venv/bin/python tools/ble_record_test.py flow|start|after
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


CMD, RES, LIVE = uuid(2), uuid(3), uuid(4)
STATE = {0: "IDLE/READY", 1: "RECORDING", 2: "PAUSED", 3: "STOPPED_FINAL", 4: "RECOVERY_REQUIRED"}
fails = 0
req_id = 100


def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    fails += 0 if cond else 1


async def command(client, q, opcode, payload=b""):
    global req_id
    req_id += 1
    await client.write_gatt_char(CMD, struct.pack("<BBHIH", 1, 0, opcode, req_id, len(payload)) +
                                 payload, response=True)
    r = await asyncio.wait_for(q.get(), 5)
    op, rid, res, plen = struct.unpack_from("<HIHH", r, 2)
    assert op == opcode and rid == req_id, r.hex()
    return res, r[12:12 + plen]


async def state(client, q):
    res, p = await command(client, q, 0x0010)
    st, _, reason, asg, sess, seg, segs = struct.unpack_from("<BBHQQQH", p, 0)
    frames, = struct.unpack_from("<Q", p, 40)
    return st, sess, seg, frames


def set_time_payload():
    now = time.time()
    return struct.pack("<QIBB", int(now), int((now % 1) * 1e9), 1, 1)


async def run(mode):
    dev = await BleakScanner.find_device_by_name("HALTER", timeout=15)
    if dev is not None:
        await forget(dev.address)
        dev = await BleakScanner.find_device_by_name("HALTER", timeout=15)
    if dev is None:
        check(False, "HALTER found")
        return
    for attempt in range(3):
        try:
            async with BleakClient(dev) as client:
                await session(client, mode)
            return
        except Exception as e:  # connection setup can fail while re-pairing; retry
            print(f"connection attempt {attempt + 1} failed: {e}")
            await asyncio.sleep(3)
    check(False, "connected within 3 attempts")


async def session(client, mode):
    if True:
        q = asyncio.Queue()
        await client.start_notify(RES, lambda _, d: q.put_nowait(bytes(d)))
        st, sess, seg, _ = await state(client, q)
        print(f"state {STATE.get(st)} session {sess} segment {seg}")
        if mode == "flow":
            check(st == 0, "starts READY")
            res, _ = await command(client, q, 0x0011, struct.pack("<H", 1))
            check(res == 0x0302, f"START without time refused with RTC_INVALID ({res:#06x})")
            res, _ = await command(client, q, 0x0021, set_time_payload())
            check(res == 0, "SET_TIME accepted")
            res, _ = await command(client, q, 0x0011, struct.pack("<H", 1))
            check(res == 0, "START accepted")
            st, sess, seg, _ = await state(client, q)
            check(st == 1 and seg == 0, f"RECORDING, segment 0 (session {sess})")
            frames = []
            await client.start_notify(LIVE, lambda _, d: frames.append(bytes(d)))
            res, _ = await command(client, q, 0x0003, bytes([1, 0, 0, 0]))
            check(res == 0, "live subscribe while recording")
            await asyncio.sleep(15)
            check(len(frames) > 100, f"live frames during recording ({len(frames)})")
            res, _ = await command(client, q, 0x0012, struct.pack("<H", 7))
            check(res == 0, "PAUSE accepted")
            st, _, _, f1 = await state(client, q)
            check(st == 2, "PAUSED")
            await asyncio.sleep(3)
            st, _, _, f2 = await state(client, q)
            check(f2 == f1, f"no samples recorded while paused ({f1} -> {f2})")
            res, _ = await command(client, q, 0x0013, struct.pack("<H", 8))
            check(res == 0, "RESUME accepted")
            st, _, seg, _ = await state(client, q)
            check(st == 1 and seg == 1, "RECORDING, new segment 1")
            await asyncio.sleep(10)
            res, _ = await command(client, q, 0x0014, struct.pack("<H", 3))
            check(res == 0, "STOP accepted")
            st, _, _, frames_total = await state(client, q)
            check(st == 3, f"STOPPED_FINAL ({frames_total} samples recorded in session)")
            check(6000 < frames_total < 8000, "about 25 s x 266.67 samples recorded")
            res, _ = await command(client, q, 0x0011, struct.pack("<H", 1))
            check(res == 0x0300, f"START after STOP refused ({res:#06x})")
        elif mode == "rate":
            check(st == 0, "starts READY")
            res, body = await command(client, q, 0x0030, struct.pack("<H", 0))
            check(res == 0, "GET_CONFIGURATION")
            version = struct.unpack_from("<I", body)[0]
            setp = struct.pack("<IHH", version, 1, 0) + struct.pack("<HBI", 0x0002, 4, 2500000)
            res, body = await command(client, q, 0x0031, setp)
            check(res == 0, "SET sample_period_ns 2,500,000 while stopped")
            check(struct.unpack_from("<I", body, 15)[0] == 2500000 and
                  struct.unpack_from("<I", body, 22)[0] == 0x800000, "result: new period and ADCMAX")
            res, caps = await command(client, q, 0x0001, b"")
            check(res == 0 and struct.unpack_from("<H", caps, 12)[0] == 2500, "capabilities period 2500 us")
            res, _ = await command(client, q, 0x0021, set_time_payload())
            check(res == 0, "SET_TIME accepted")
            res, _ = await command(client, q, 0x0011, struct.pack("<H", 1))
            check(res == 0, "START accepted")
            await asyncio.sleep(10)
            res, _ = await command(client, q, 0x0031, struct.pack("<IHH", version + 1, 1, 0) +
                                   struct.pack("<HBI", 0x0002, 4, 3750000))
            check(res == 0x0300, f"SET while recording refused ({res:#06x})")
            await asyncio.sleep(10)
            res, _ = await command(client, q, 0x0014, struct.pack("<H", 3))
            check(res == 0, "STOP accepted")
            st, sess, _, frames_total = await state(client, q)
            check(7600 < frames_total < 8400, f"about 20 s x 400 SPS recorded ({frames_total}, session {sess})")
        elif mode == "start":
            res, _ = await command(client, q, 0x0021, set_time_payload())
            check(res == 0, "SET_TIME accepted")
            res, _ = await command(client, q, 0x0011, struct.pack("<H", 1))
            check(res == 0, "START accepted")
            await asyncio.sleep(8)
            st, sess, seg, frames = await state(client, q)
            check(st == 1, f"RECORDING session {sess} segment {seg}, {frames} samples")
        elif mode == "after":
            check(st == 4, "after reset: not recording (RECOVERY_REQUIRED, time invalid)")
            res, _ = await command(client, q, 0x0013, struct.pack("<H", 8))
            check(res == 0x0302, f"RESUME before time restore refused ({res:#06x})")
            res, _ = await command(client, q, 0x0021, set_time_payload())
            check(res == 0, "SET_TIME (authorized restore) accepted")
            st, _, _, _ = await state(client, q)
            check(st == 4, "time restore alone does not resume")
            res, _ = await command(client, q, 0x0013, struct.pack("<H", 8))
            check(res == 0, "explicit RESUME accepted")
            st, sess2, seg2, _ = await state(client, q)
            check(st == 1 and sess2 == sess and seg2 == seg + 1,
                  f"RECORDING, same session {sess2}, new segment {seg2}")
            await asyncio.sleep(5)
            res, _ = await command(client, q, 0x0014, struct.pack("<H", 3))
            check(res == 0, "STOP accepted")


if __name__ == "__main__":
    asyncio.run(run(sys.argv[1] if len(sys.argv) > 1 else "flow"))
    print("BLE record test:", "PASS" if fails == 0 else f"FAIL ({fails})")
    sys.exit(1 if fails else 0)
