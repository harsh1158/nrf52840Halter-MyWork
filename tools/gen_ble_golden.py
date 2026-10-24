#!/usr/bin/env python3
"""Golden BLE vectors packed from the baseline wire schema JSON (field offsets/sizes).

Independent of the C codec: every field is placed by the schema's own offset and
size. D-9 renames capabilities/time_anchor `sample_rate_hz` to `sample_period_us`
(same offset and size). Output: tests/host/golden/ble_*.bin
Run: python3 tools/gen_ble_golden.py
"""
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCHEMA = json.loads((ROOT / "docs/baseline/HALTER_BLE_Wire_Schema_v0.1.json").read_text())
RENAMED = {"sample_rate_hz": "sample_period_us"}  # D-9


def pack(fields, size, values):
    out = bytearray(size)
    for name, off, length, typ in fields:
        name = RENAMED.get(name, name)
        if not isinstance(length, int):
            continue
        if str(typ).startswith("zero"):
            v = 0
        else:
            v = values[name]
        out[off:off + length] = int(v).to_bytes(length, "little")
    return bytes(out)


def payload(name):
    p = SCHEMA["payloads"][name]
    return p["fields"], p.get("size", p.get("header_size"))


caps = pack(*payload("capabilities"), {
    "schema_version": 1, "payload_length": 20, "protocol_major": 1, "protocol_minor": 0,
    "feature_flags": 0, "max_command_size": 512, "minimum_live_att_mtu": 64,
    "sample_period_us": 3750, "max_channel_count": 1, "supported_lead_modes_mask": 0x02,
    "sample_format": 1, "max_batch_sample_frames": 24})

status = pack(*payload("device_status"), {
    "schema_version": 1, "payload_length": 72, "flags": 0x0001, "status_sequence": 0x01020304,
    "device_state": 2, "recording_state": 1, "lead_mode": 1, "channel_count": 1,
    "lead_status_mask": 0x03, "battery_percent": 255, "battery_state": 0, "storage_state": 1,
    "storage_percent_remaining": 97, "rtc_valid": 1, "time_quality": 2,
    "active_fault_severity": 0, "active_fault_code": 0, "live_stream_state": 1,
    "current_sample_index": 0x0000000100000002, "utc_epoch_seconds": 1800000000,
    "utc_subsecond_nanoseconds": 750000000, "assignment_id": 42, "session_id": 9,
    "segment_id": 1, "estimated_remaining_seconds": 0xFFFFFFFF})

live_fields, live_hdr = payload("live_ecg")
samples = b"".join((((v * 1000) & 0xFFFFFF)).to_bytes(3, "little") for v in range(-12, 12))
live = pack(live_fields, live_hdr, {
    "frame_version": 1, "frame_type": 1, "flags": 0x0001, "stream_id": 5,
    "packet_sequence": 77, "first_sample_index": 266, "sample_count": 24,
    "channel_count": 1, "sample_format": 1}) + samples

# Command/result headers from the schema too.
cmd_f = SCHEMA["command_header"]["fields"]
res_f = SCHEMA["result_header"]["fields"]
cmd_sub = pack(cmd_f, SCHEMA["command_header"]["size"], {
    "protocol_major": 1, "protocol_minor": 0, "opcode": 0x0003, "request_id": 0xA0B0C0D0,
    "payload_length": 4}) + bytes([0x01, 0x00, 0x00, 0x00])
sub_res = (5).to_bytes(4, "little") + bytes([24, 1, 0, 0]) + (266).to_bytes(8, "little")
res_sub = pack(res_f, SCHEMA["result_header"]["size"], {
    "protocol_major": 1, "protocol_minor": 0, "opcode": 0x0003, "request_id": 0xA0B0C0D0,
    "result_code": 0, "payload_length": len(sub_res)}) + sub_res

out = ROOT / "tests" / "host" / "golden"
for name, data in {"ble_caps.bin": caps, "ble_status.bin": status, "ble_live_24.bin": live,
                   "ble_cmd_subscribe.bin": cmd_sub, "ble_res_subscribe.bin": res_sub}.items():
    (out / name).write_bytes(data)
    print(name, len(data))
