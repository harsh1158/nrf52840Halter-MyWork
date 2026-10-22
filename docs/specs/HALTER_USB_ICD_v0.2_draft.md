# HALTER USB Interface Control Document

**Document ID:** HALTER-USB-ICD-001
**Version:** 0.2 draft (extends USB ICD v0.1)
**Date:** 2026-10-22
**Status:** Candidate for review. Not baseline until approved. USB routing on the board is still unverified (OQ-008).

v0.1 remains authoritative for anything not changed here: 32-byte frame header, CRC rules, transfer model, reclamation safety. Authentication payloads stay **OPEN**.

## 1. Transport

Vendor-specific interface, Full-Speed bulk IN/OUT, 64-byte packets. HALTER frames are a byte stream across packets. Export only while acquisition is stopped (`ERR_ACQUISITION_ACTIVE` otherwise).

## 2. Frame header

Unchanged (v0.1 section 3). Maximum frame 4,150 bytes; control payload at most 1,024 bytes.

## 3. Requests and responses (fixes U-1)

- A response uses frame type `request_type | 0x80` and the request's `transfer_id` and `sequence`. `status_code` carries the result (v0.1 section 7 codes).
- Exception: the response to `READ_EXPORT_CHUNK` is an `EXPORT_DATA` (0x08) frame.
- `ERROR` (0x7F) is sent only when the request cannot be attributed: bad magic, bad header CRC, length overrun, unknown frame type. Payload: `error_code u16, offending_frame_type u8, reserved u8, detail u32` (8 bytes).
- A non-OK response carries an empty payload unless stated.

| Type | Request | Request payload | Response payload |
|---|---|---|---|
| 0x01 | HELLO | 3.1 (8) | 3.1 (16) |
| 0x02 | GET_DEVICE_INFO | empty | 3.2 (36) |
| 0x03 | AUTH_BEGIN | **OPEN** | **OPEN** |
| 0x04 | AUTH_RESPONSE | **OPEN** | **OPEN** |
| 0x05 | LIST_RECORDINGS | 3.3 (8) | 3.3 |
| 0x06 | BEGIN_EXPORT | 3.4 (48) | 3.4 (80) |
| 0x07 | READ_EXPORT_CHUNK | 3.5 (16) | EXPORT_DATA (v0.1) |
| 0x09 | ACK_VERIFIED_CHUNK | 3.6 (16) | 3.6 (8) |
| 0x0A | GET_TRANSFER_STATUS | empty | 3.7 (44) |
| 0x0B | FINALIZE_EXPORT | 3.8 (56) | 3.8 (44) |
| 0x0C | CANCEL_TRANSFER | empty | empty |
| 0x0D | AUTHORIZE_RECLAMATION | any | always `ERR_RECLAMATION_DISABLED` in V1 |
| 0x0E | GET_EVENT_HISTORY | 3.9 (8) | 3.9 |
| 0x10 | GET_CONFIGURATION (new) | as BLE 4.4 | as BLE 4.4 |
| 0x11 | SET_CONFIGURATION (new) | as BLE 4.5 | as BLE 4.4; service-authorized, stopped only |
| 0x12 | GET_TIME_STATUS (new) | empty | BLE time anchor (28) |

### 3.1 HELLO

Request: `host_major u8, host_minor u8, reserved u16, host_max_frame u32`.
Response: `major u8, minor u8, reserved u16, max_frame u32, max_control_payload u16, chunk_size u16 (4096), feature_flags u32` (16). Feature bit0: RAW24 canonical export available.

### 3.2 GET_DEVICE_INFO response (36)

`device_uid u64`, firmware info (BLE section 4.8, 24 bytes), `recording_state u8, device_state u8, storage_state u8, time_quality u8`. No patient identifiers.

### 3.3 LIST_RECORDINGS

Request: `page_token u32 (0 = first), max_entries u16, reserved u16`.
Response: `next_page_token u32 (0 = end), entry_count u16, reserved u16`, then 64-byte entries:

| Off | Size | Field |
|---:|---:|---|
| 0 | 8 | assignment_id |
| 8 | 8 | session_id |
| 16 | 2 | segment_count |
| 18 | 1 | lead_mode |
| 19 | 1 | channel_count |
| 20 | 1 | export_state (0 not exported, 1 in progress, 2 verified) |
| 21 | 3 | reserved |
| 24 | 8 | first_transaction_sequence |
| 32 | 8 | last_transaction_sequence |
| 40 | 8 | sample_frame_count |
| 48 | 8 | start_utc_seconds |
| 56 | 8 | estimated_archive_bytes |

At most 15 entries per response (1,024-byte limit).

### 3.4 BEGIN_EXPORT (start or resume)

Request (48):

| Off | Size | Field |
|---:|---:|---|
| 0 | 8 | session_id |
| 8 | 8 | assignment_id |
| 16 | 16 | archive_id (zero for a new export) |
| 32 | 8 | resume_transfer_id (zero for a new export) |
| 40 | 4 | highest_verified_chunk (0xFFFFFFFF none) |
| 44 | 1 | archive_format_major (1) |
| 45 | 1 | archive_format_minor (0) |
| 46 | 2 | flags: bit0 resume |

Response (80):

| Off | Size | Field |
|---:|---:|---|
| 0 | 16 | archive_id |
| 16 | 8 | transfer_id |
| 24 | 8 | total_length (0xFFFF... if unknown until finalize) |
| 32 | 4 | chunk_size = 4096 |
| 36 | 4 | chunk_count (0xFFFFFFFF if unknown) |
| 40 | 4 | next_chunk_index |
| 44 | 1 | archive_format_major |
| 45 | 1 | archive_format_minor |
| 46 | 2 | flags: bit0 length/digest unknown until finalize |
| 48 | 32 | sha256 of the archive (zero if unknown) |

On resume the device checks that archive identity and source data are unchanged (`ERR_ARCHIVE_CHANGED` otherwise) and returns `next_chunk_index = highest_verified_chunk + 1`.

### 3.5 READ_EXPORT_CHUNK request (16)

`chunk_index u32, reserved u32, archive_offset u64`. Offset must equal `chunk_index * 4096` (`ERR_INVALID_OFFSET`).

### 3.6 ACK_VERIFIED_CHUNK

Request: `chunk_index u32, chunk_crc32 u32, archive_offset u64`. Sent only after the host has durably written and checked the chunk.
Response: `highest_contiguous_acked u32, reserved u32`.

### 3.7 GET_TRANSFER_STATUS response (44)

`transfer_state u8 (0 none, 1 active, 2 complete, 3 cancelled), reserved 3`, `archive_id 16`, `transfer_id u64`, `next_chunk_index u32`, `chunk_count u32`, `highest_contiguous_acked u32`, `reserved u32`.

### 3.8 FINALIZE_EXPORT

Request: `archive_id 16, host_sha256 32, total_length u64`.
Response: `match u8 (1 = digests and length agree), reserved 3, device_sha256 32, total_length u64`. Only a match records EXPORT_VERIFIED (journal + event). This never authorizes reclamation.

### 3.9 GET_EVENT_HISTORY

Request: `first_event_sequence u32, max_events u16, reserved u16`.
Response: `next_event_sequence u32, event_count u16, flags u16`, then events in BLE v1 event encoding.

## 4. Export archive format v1 (fixes U-3)

Independent of NAND page layout. The SHA-256 covers every archive byte.

```
Archive header (64)
Section 1..n: section header (16) + section data
Archive trailer (16)
```

### 4.1 Archive header (64)

| Off | Size | Field |
|---:|---:|---|
| 0 | 4 | magic 'HLAR' |
| 4 | 1 | format_major = 1 |
| 5 | 1 | format_minor = 0 |
| 6 | 2 | header_size = 64 |
| 8 | 8 | device_uid |
| 16 | 8 | assignment_id (pseudonymous) |
| 24 | 8 | session_id |
| 32 | 16 | archive_id |
| 48 | 8 | export_utc_seconds |
| 56 | 2 | section_count |
| 58 | 2 | flags = 0 |
| 60 | 4 | header_crc32 over bytes 0..59 |

### 4.2 Section header (16)

`section_type u16, flags u16, data_length u32, item_count u32, data_crc32 u32`.

| Type | Section | Items |
|---|---|---|
| 0x0001 | MANIFEST | session summary then segment manifests, in NAND payload encoding (sections 5.4, 5.5) |
| 0x0002 | ECG_TRANSACTIONS | transaction records (4.3), ascending transaction sequence |
| 0x0003 | GAPS | 16-byte gap entries (NAND 5.4) including invalid/uncertain pages |
| 0x0004 | EVENTS | events for the session, BLE v1 event encoding with u16 length prefix |

### 4.3 Transaction record

48-byte header followed by `payload_length` bytes copied unchanged from the validated NAND page:

| Off | Size | Field |
|---:|---:|---|
| 0 | 8 | transaction_sequence |
| 8 | 8 | segment_id |
| 16 | 8 | first_sample_sequence |
| 24 | 4 | sample_count |
| 28 | 4 | payload_length |
| 32 | 1 | encoding (0x01 RAW24) |
| 33 | 1 | lead_mode |
| 34 | 1 | channel_count |
| 35 | 1 | flags: bit0 ECC corrected on read |
| 36 | 8 | utc_anchor_seconds |
| 44 | 4 | utc_anchor_subsec_ns |

Only pages that passed every validity rule are exported as transactions. Invalid pages appear as GAPS entries; samples are never invented.

### 4.4 Archive trailer (16)

`magic 'HLAE' 4, section_count u32, total_length u64` (total archive length including trailer).

## 5. Firmware update over USB

**Proposal, OPEN.** Options: MCUmgr SMP over a CDC ACM interface (same MCUboot image path as BLE), or the UF2 bootloader for engineering only. No HALTER frame type is defined for firmware until the bootloader decision and signing design (OQ-016) are approved. Updates are refused while recording.

## 6. Changes from v0.1

| Change | Fixes |
|---|---|
| Response type = request \| 0x80; ERROR only for unattributable frames | U-1 |
| All non-OPEN payloads defined | U-2 |
| Archive format v1 | U-3 |
| New types 0x10-0x12: configuration and time status | consistency with BLE |
| Firmware update over USB recorded as OPEN proposal | gap |
