# HALTER BLE Interface Control Document

**Document ID:** HALTER-BLE-ICD-001
**Version:** 0.3 draft (extends BLE ICD v0.2 and Wire Schema v0.1; storage per NAND Layout v0.6 draft)
**Date:** 2026-10-22
**Status:** Candidate for review. Not baseline until approved.

v0.2 and the wire schema remain authoritative for everything this draft does not change. Changes are listed in section 11. Security payloads stay **OPEN**; nothing here defines cryptography.

**Scope boundary (A214, confirmed):** BLE carries live ECG, status, events, authorized control, configuration and firmware-update transport. BLE never transfers or replays historical ECG. "Sync" over BLE in this document means status, events, recording state and export status only.

## 1. GATT

| Attribute | UUID | Properties | Max value |
|---|---|---|---|
| HALTER Service | `6f3a0001-8d7b-4c21-a5e2-3b7f00000000` | Primary | |
| Command RX | `6f3a0002-...` | Write | MTU-3 |
| Command Result TX | `6f3a0003-...` | Indicate | MTU-3 |
| Live ECG TX | `6f3a0004-...` | Notify | MTU-3 |
| Device Status | `6f3a0005-...` | Read, Notify | 72 |
| Event TX | `6f3a0006-...` | Notify | MTU-3 |
| Capabilities | `6f3a0007-...` | Read | 20 |
| MCUmgr SMP (OTA, section 9) | `8d53dc1d-1db7-4cd3-868b-8a527460aa84` | Write w/o rsp, Notify | Standard Zephyr SMP service; only when OTA is enabled |

All HALTER characteristics require an encrypted link.

## 2. Common encoding

Little-endian, field-by-field, reserved bytes zero on transmit. Enums are those of the wire schema plus section 10 of this document.

## 3. Command RX framing (fixes B-1)

The first byte of every Command RX write selects the framing:

| First byte | Meaning |
|---|---|
| 0x01..0x7F | Unfragmented command; byte is `protocol_major` (v0.2 section 5.1) |
| 0xF1 | Fragment envelope version 1 |
| 0x00, 0x80..0xF0, 0xF2..0xFF | Reserved; reject with `ERR_UNSUPPORTED_VERSION` |

Fragment envelope (8 bytes + data):

| Offset | Size | Field |
|---:|---:|---|
| 0 | 1 | envelope = 0xF1 |
| 1 | 1 | flags: bit0 START, bit1 END, others 0 |
| 2 | 2 | transfer_id |
| 4 | 2 | fragment_index (from 0) |
| 6 | 2 | total_length (<= 512) |
| 8 | n | fragment bytes |

The same envelope is used on Command Result TX when a result exceeds MTU-3. Limits: one reassembly per direction per connection, 512 bytes, 5 s timeout.

## 4. Commands and results

Header formats are unchanged (command 10 bytes, result 12 bytes). "Payload" below follows the header.

| Opcode | Command | Request payload | Result payload | Roles |
|---|---|---|---|---|
| 0x0001 | GET_CAPABILITIES | empty | Capabilities (20) | all |
| 0x0002 | GET_STATUS | empty | Device status (72) | all |
| 0x0003 | SUBSCRIBE_LIVE | 4 (schema) | 4.1 (16) | patient, service |
| 0x0004 | UNSUBSCRIBE_LIVE | empty | empty | patient, service |
| 0x0005 | GET_EVENT_HISTORY | 6 (schema) | 4.2 | patient, service |
| 0x0006 | REPORT_PHONE_STATUS | 4.9 (1) | empty | patient, service |
| 0x0010 | GET_RECORDING_STATE | empty | 4.3 (56) | all |
| 0x0011 | START_RECORDING | 2 (reason) | empty, or ACCEPTED then event | per lifecycle policy |
| 0x0012 | PAUSE_RECORDING | 2 | same | per lifecycle policy |
| 0x0013 | RESUME_RECORDING | 2 | same | per lifecycle policy |
| 0x0014 | STOP_RECORDING | 2 | same | per lifecycle policy |
| 0x0020 | GET_TIME_STATUS | empty | Time anchor (28) | all |
| 0x0021 | SET_TIME | 14 (schema) + TimeSource (10.1) | Time anchor (28) | service |
| 0x0030 | GET_CONFIGURATION | 4.4 request | 4.4 | all (non-secret) |
| 0x0031 | SET_CONFIGURATION | 4.5 | 4.4 (new config) | service, recording stopped |
| 0x0040 | AUTH_SESSION_START | **OPEN** | **OPEN** | |
| 0x0041 | AUTH_SESSION_FINISH | **OPEN** | **OPEN** | |
| 0x0050 | GET_PRESCRIPTION_STATUS | empty | 4.6 (32) | all |
| 0x0051 | PROVISION_PRESCRIPTION | **OPEN** (signed envelope) | empty | service |
| 0x0060 | GET_TRANSFER_STATUS | empty | 4.7 (36) | all |
| 0x0061 | AUTHORIZE_RECLAMATION | any | always `ERR_NOT_AUTHORIZED` in V1 | none |
| 0x0070 | GET_FIRMWARE_INFO | empty | 4.8 (24) | all |
| 0x0071 | REQUEST_FOTA | 9.2 | 9.2 | service |

### 4.1 SUBSCRIBE_LIVE result (16)

| Off | Size | Field |
|---:|---:|---|
| 0 | 4 | stream_id |
| 4 | 1 | effective_frames_per_notification |
| 5 | 1 | channel_count |
| 6 | 2 | reserved |
| 8 | 8 | start_sample_index |

### 4.2 GET_EVENT_HISTORY result (event sync)

| Off | Size | Field |
|---:|---:|---|
| 0 | 4 | next_event_sequence (to request next page) |
| 4 | 2 | event_count |
| 6 | 1 | flags: bit0 more available, bit1 requested range partly lost (log wrapped) |
| 7 | 1 | reserved |
| 8 | var | events, each in v1 event encoding (`total_length` at byte 1) |

Result size is at most 500 bytes payload, sent fragmented if needed. Events come from the NAND event ring, so history survives disconnects. Sync procedure: the app stores the last sequence it received and requests from there after each reconnect.

#### 4.2.1 Stored event to BLE v1 event mapping

Stored events are 8 bytes (NAND v0.6 section 4.3). The device expands each to the v1 event encoding:

| v1 field | Value |
|---|---|
| event_sequence | ring sequence (NAND v0.6 section 5.1) |
| event_code | stored code |
| severity, source | from the event code registry (NAND v0.6 section 10b) |
| flags | 0 |
| time_quality | VALIDATED if page epoch is nonzero and RTC was valid, else INVALID |
| sample_index | 0xFFFFFFFFFFFFFFFF (not applicable) |
| utc_epoch_seconds | page epoch + `time_ref` seconds |
| utc_subsecond_nanoseconds | 0 |
| assignment_id | 0 (not stored per event) |
| session_id | page `session_id` (zero-extended) |
| segment_id | 0 |
| event_data_length, event_data | 4, stored `data` |

Live Event TX notifications use the same mapping.

### 4.3 GET_RECORDING_STATE result (56)

| Off | Size | Field |
|---:|---:|---|
| 0 | 1 | recording_state |
| 1 | 1 | lead_mode |
| 2 | 2 | last_transition_reason |
| 4 | 8 | assignment_id |
| 12 | 8 | session_id |
| 20 | 8 | segment_id |
| 28 | 2 | segment_count (1 + number of resumes) |
| 30 | 2 | reserved |
| 32 | 8 | session_start_utc_seconds |
| 40 | 8 | recorded_sample_frames |
| 48 | 4 | missed_samples (session total, hardware count) |
| 52 | 4 | estimated_remaining_seconds (0xFFFFFFFF unknown) |

`assignment_id` is 0 until assignments are defined; `session_id` is the 32-bit storage session id zero-extended; `segment_id` is the segment number.

### 4.4 GET_CONFIGURATION

Request: `key_count u16`, then `key u16 x key_count` (key_count 0 means all keys).
Result: `config_version u32`, `entry_count u16`, `reserved u16`, then entries `key u16, length u8, value`. Keys and access rules: NAND Layout v0.6 section 10a.

### 4.5 SET_CONFIGURATION

`expected_config_version u32`, `entry_count u16`, `reserved u16`, entries as 4.4. All-or-nothing. Rejects with `ERR_INVALID_STATE` while recording, `ERR_INVALID_ARGUMENT` on unknown key, bad length, out-of-range or read-only key, and `ERR_BUSY` if `expected_config_version` does not match (concurrent change). On success the configuration record is written to internal flash (key 0x0004, NAND v0.6 s6) before the result is sent; if that write fails the result is `ERR_INTERNAL` and nothing changes. Implemented keys: 0x0001, 0x0002 (writable), 0x0005, 0x00F0 (read-only); other registry keys are rejected as unknown until they have behavior. `sample_period_ns` must be an exact ADS1293 rate with a whole-microsecond period (D-10). Capabilities `sample_period_us` follows the configuration.

### 4.6 GET_PRESCRIPTION_STATUS result (32)

| Off | Size | Field |
|---:|---:|---|
| 0 | 1 | state: 0 NONE, 1 PROVISIONED, 2 ACTIVE, 3 EXPIRED, 4 REVOKED, 5 INVALID |
| 1 | 3 | reserved |
| 4 | 4 | duration_seconds |
| 8 | 8 | start_by_utc_seconds |
| 16 | 8 | recording_start_utc_seconds (0 if not started) |
| 24 | 8 | expiry_utc_seconds (0 if not started) |

### 4.7 GET_TRANSFER_STATUS result (36), USB export status only

| Off | Size | Field |
|---:|---:|---|
| 0 | 1 | export_state: 0 NONE, 1 USB_IN_PROGRESS, 2 USB_VERIFIED, 3 USB_INTERRUPTED |
| 1 | 3 | reserved |
| 4 | 8 | session_id |
| 12 | 16 | archive_id |
| 28 | 4 | chunks_acknowledged |
| 32 | 4 | chunk_count |

### 4.9 REPORT_PHONE_STATUS request (1)

`phone_status u8`: bit0 internet available, bit1 status known, others 0. Stored in RAM and written to page status bits 1-2 (NAND v0.6 section 4.2). Cleared to unknown on disconnect.

### 4.8 GET_FIRMWARE_INFO result (24)

| Off | Size | Field |
|---:|---:|---|
| 0 | 1 | version_major |
| 1 | 1 | version_minor |
| 2 | 1 | version_patch |
| 3 | 1 | build_type: 0 engineering, 1 production |
| 4 | 4 | build_number |
| 8 | 4 | security_version (anti-rollback counter; 0 until OQ-016) |
| 12 | 8 | source_hash (first 8 bytes of git commit) |
| 20 | 1 | image_state: 0 confirmed, 1 test (pending confirm) |
| 21 | 1 | bootloader: 0 unknown, 1 Adafruit UF2, 2 MCUboot |
| 22 | 2 | reserved |

## 5. Notifications

| Characteristic | When | Payload |
|---|---|---|
| Live ECG TX | while subscribed | v0.2 section 6 frame |
| Device Status | on change, and every `status_notify_interval_s` | 72-byte status, or change hint (5.2) |
| Event TX | each new event | v1 event, or change hint (5.2) |
| Command Result TX | each command | result header + payload |

### 5.1 Live ECG payload order (fixes B-2)

Interleaved by sample frame: `f0c0 f0c1 f0c2 f1c0 f1c1 f1c2 ...`, each sample 3-byte signed little-endian. Same order as NAND RAW24.

### 5.2 Small-MTU change hint (fixes B-4)

If a status or event value does not fit in MTU-3, the device notifies a 6-byte hint instead:

| Off | Size | Field |
|---:|---:|---|
| 0 | 1 | marker = 0xFE (not a valid schema_version) |
| 1 | 1 | kind: 1 status changed, 2 event available |
| 2 | 4 | status_sequence or event_sequence |

The app then reads Device Status (long read) or calls GET_EVENT_HISTORY.

### 5.3 Event size bound (fixes B-5)

`event_data_length` <= 180, so `total_length = 60 + event_data_length` <= 240 fits u8 and one notification at MTU 247.

## 6. Live stream behavior

Unchanged from v0.2: batching formula, gap flag bit, new `stream_id` per subscription and reconnect, no replay.

## 7. Time

`time_anchor` and `SET_TIME` per schema; sub-second unit is nanoseconds (B-6). TimeSource enum in 10.1.

## 8. Authorization

Unchanged and **OPEN** (OQ-015). Firmware enforces roles from authenticated claims. Development builds use an isolated test-only fake provider that cannot be compiled into a production build.

## 9. Firmware update (OTA) over BLE

### 9.1 Proposal (needs approval; OQ-016 remains OPEN)

- Bootloader: MCUboot with two image slots in internal flash, image upload through the standard Zephyr MCUmgr SMP BLE service. This is the NCS-standard path, with existing Android libraries (nRF Connect Device Manager).
- The dev board currently has the Adafruit UF2 bootloader. Moving to MCUboot is a decision to take before WBS 3.1; UF2 drag-and-drop stays the engineering fallback.
- The NAND is never used to stage firmware images; it holds patient data only.
- Flash feasibility (1 MB internal) must be measured: MCUboot about 48 KB, two equal slots of about 470 KB each, plus settings.
- Image signing algorithm, keys, key custody, anti-rollback: **OPEN**. Engineering builds use MCUboot's development key, which is never accepted by production images.

### 9.2 REQUEST_FOTA gate

Request (4): `action u8` (1 enable SMP for upload, 2 disable, 3 confirm running image), `reserved u8`, `window_seconds u16`.
Result (4): `smp_enabled u8`, `reserved u8`, `window_remaining_seconds u16`.

Rules: rejected with `ERR_INVALID_STATE` unless recording is stopped (EMB-OTA-002); service role only; SMP service is hidden or rejects writes outside an enabled window; every step is logged as an event (0x0803/0x0804); after reboot the new image runs as "test" and confirms only after the post-update checks pass (EMB-OTA-007), otherwise MCUboot reverts.

## 10. Enum additions

### 10.1 TimeSource (fixes B-3)

0 UNKNOWN, 1 SERVICE_MANUAL, 2 SERVICE_NETWORK_TIME, 3 FACTORY.

### 10.2 Event codes

NAND Layout v0.6 section 10b (shared registry).

### 10.3 Sample period instead of sample rate (D-9, 2026-10-24)

The ECG rate is 266.67 SPS (not an integer), so wherever wire schema v0.1 has `sample_rate_hz` (u16) this ICD uses **`sample_period_us`** (u16, microseconds; 3,750 under D-9). Affected: capabilities offset 12, time_anchor offset 24. Sizes and offsets are unchanged. The app maps sample index `n` to time as `anchor_time + (n - anchor_sample_index) x sample_period_us`.

## 11. Changes from v0.2 / schema v0.1

| Change | Fixes |
|---|---|
| Command RX first byte 0xF1 = fragment envelope; fragments also allowed on results | B-1 |
| Live payload interleaved by sample frame | B-2 |
| TimeSource enum defined | B-3 |
| 6-byte change hint at small MTU | B-4 |
| event_data_length <= 180 | B-5 |
| Result payloads defined for all non-OPEN commands | gaps |
| Configuration TLV and key registry | gap |
| OTA proposal via MCUboot + MCUmgr SMP, gated by REQUEST_FOTA | gap |
| AUTHORIZE_RECLAMATION always rejected over BLE | A214 |
| REPORT_PHONE_STATUS (0x0006) | D-6 |
| D-9: `sample_rate_hz` (u16) replaced by `sample_period_us` (u16, 3750 for 266.67 SPS) in capabilities (offset 12) and time anchor (offset 24); same size and offsets (section 10.3) | D-9 |
| Event history from NAND event ring; stored-to-v1 event mapping | NAND v0.6 |
