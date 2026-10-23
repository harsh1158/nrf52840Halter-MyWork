# HALTER NAND Storage Layout Specification

**Document ID:** HALTER-NAND-LAYOUT-001
**Version:** 0.5 draft (extends HALTER_Storage_Format_Spec_v0.4)
**Date:** 2026-10-22
**Status:** SUPERSEDED by v0.6 draft (2026-10-23). Kept for history.

**Previous status:** Candidate for review. Not baseline until approved. Nothing here is hardware-validated.

Values marked **CANDIDATE** are proposals that close gaps S-1 to S-9 (see `docs/baseline_manifest.md`). Values marked **TBD-SIZE** depend on measurement (OQ-012). Values marked **VERIFY** depend on the fitted NAND (OQ-003).

## 1. Device geometry

| Item | Value | Source |
|---|---|---|
| Part | Alliance AS5F38G04SND-08LIN, 1 device on SPI (owner-stated) | Feasibility report; owner |
| Page | 4,096 B main + 256 B spare | Datasheet Rev 3.2 (VERIFY on hardware) |
| Block | 64 pages = 256 KiB main | Datasheet |
| Blocks | 4,096 (minimum 4,016 valid) | Datasheet |
| Page address | `block * 64 + page` (18-bit row address) | |
| Programs per page | 1 (no partial page program) | Parameter page |
| ECC | Device internal ECC, always enabled | Datasheet |
| Factory bad-block mark | Location per datasheet (typically spare byte 0 of page 0 and/or page 1 not 0xFF) | **VERIFY** before first erase/program |

### 1.1 Spare area

The application does **not** write the spare area. It holds the factory bad-block mark and ECC data. All HALTER metadata lives in main-area records.

## 2. Block layout

A205 requires logical pools, not rigid partitions. The layout therefore has one small fixed region (to find the format on boot) and one dynamic region whose block roles are recorded in metadata and are self-identifying from page contents.

```
Block 0 ........ 7   ANCHOR region (fixed). Superblock records.
Block 8 ........ 4095 DYNAMIC region. Each block holds one role at a time:
                      META, EVENT, ECG, or FREE (erased+verified), or BAD.
```

| Pool | Blocks | Contents | Notes |
|---|---|---|---|
| ANCHOR | 0-7 (fixed) | Superblock records | First two good blocks are used (A then B); others spare. |
| META | 64 (TBD-SIZE) | Checkpoints, journal, segment manifests, session summaries, configuration, bad-block table | Pre-erased capacity for one recording must exist before start (A217). |
| EVENT | 32 (TBD-SIZE) | Event/notification log | Survives ECG reclamation (EMB-STOR-008). |
| HARD RESERVE | 16 (TBD-SIZE) | Pre-erased blocks for safe stop: final manifests, events, checkpoint | Never used for ECG. |
| ECG | Remainder of healthy blocks | ECG transaction pages | Allocated sequentially from the pre-erased pool. |
| BAD | Factory + runtime | Never programmed or erased | Up to 80 at datasheet minimum, plus runtime growth. |

### 2.1 Capacity per ECG block (RAW24, 250 SPS)

| Mode | Samples/page | Seconds/page | Seconds/block | ECG blocks/day |
|---|---|---|---|---|
| One channel | 1,308 | 5.232 | 334.8 (5.58 min) | 258.1 |
| Three channel | 436 frames | 1.744 | 111.6 (1.86 min) | 774.2 |

With 4,016 good blocks minus 8 + 64 + 32 + 16 = 120 for anchor and pools, about 3,896 ECG blocks remain: about 15.1 days one-channel and 5.0 days three-channel, before runtime bad blocks. These are estimates, not retention claims.

### 2.2 Erase policy (A217)

- No erase while acquisition is active, in any pool.
- META and EVENT pools must hold enough pre-erased blocks for the whole planned recording plus the hard reserve before start is allowed.
- If any pool's pre-erased count reaches its hard reserve during recording, firmware performs the safe stop and reports `STORAGE_FULL_OR_STOP_REQUIRED`.

## 3. Common record frame

Every programmed page is one self-validating record. All multi-byte fields are little-endian. Records are serialized field by field; no C struct casts.

```
Offset  Size  Field
     0     4  magic            = 'HLPG' 48 4C 50 47          (S-1, CANDIDATE)
     4     2  format_version   = 0x0001                      (S-3, CANDIDATE)
     6     2  header_size      = 84 for ECG, 40 for others
     8     1  record_type      (section 3.1)                 (S-4, CANDIDATE)
     9     1  flags            = 0 in v1; nonzero rejected   (S-7, CANDIDATE)
    10     2  type-specific
    12   ...  type-specific header, then payload area
  4080     4  commit_signature = 'HCMT' 48 43 4D 54          (S-2, CANDIDATE)
  4084     4  crc32            CRC-32/IEEE over [0,4084) and [4088,4096)
  4088     8  sequence_echo    must equal the header's sequence field
```

All payload-area bytes after `payload_length` are 0xFF and are checked on read (S-8, CANDIDATE).

### 3.1 Record types

| Value | Name | Header | Sequence space |
|---|---|---|---|
| 0x01 | ECG_TRANSACTION | 84 B (section 4) | ECG transaction sequence |
| 0x10 | SUPERBLOCK | 40 B | metadata sequence |
| 0x11 | CHECKPOINT | 40 B | metadata sequence |
| 0x12 | JOURNAL | 40 B | metadata sequence |
| 0x13 | SEGMENT_MANIFEST | 40 B | metadata sequence |
| 0x14 | SESSION_SUMMARY | 40 B | metadata sequence |
| 0x15 | CONFIGURATION | 40 B | metadata sequence |
| 0x16 | EVENT_BATCH | 40 B | metadata sequence |
| 0x17 | BAD_BLOCK_TABLE | 40 B | metadata sequence |
| other | reserved | | rejected |

Two independent 64-bit sequences, each strictly increasing for the life of the device and never reset: the **ECG transaction sequence** and the **metadata sequence**. On recovery, the next value is the highest valid value found plus one.

### 3.2 Validity rules (all must pass; S-10)

1. NAND read reports no uncorrectable ECC error (corrected: accept if the rest passes; record telemetry).
2. magic, format_version, header_size match the record type; record_type known; flags zero.
3. `payload_length` within the payload area for the type; unused payload bytes all 0xFF.
4. Type-specific checks (sections 4-5).
5. commit_signature correct, sequence_echo equals header sequence, CRC matches.

A page whose bytes are all 0xFF is **erased**, not invalid. Any other failing page is **invalid**: treated as consumed, never reprogrammed, and its interval marked uncertain.

## 4. ECG transaction page (record type 0x01)

Layout is the baseline (Storage Spec v0.4 section 4) with candidate values filled in.

| Offset | Size | Field | Rule |
|---:|---:|---|---|
| 0 | 4 | magic | 'HLPG' |
| 4 | 2 | format_version | 0x0001 |
| 6 | 2 | header_size | 84 |
| 8 | 1 | record_type | 0x01 |
| 9 | 1 | flags | 0 |
| 10 | 1 | lead_mode | 1 = ONE_LEAD (1 ch), 2 = THREE_LEAD (3 ch); 0 rejected (S-5) |
| 11 | 1 | encoding | 0x01 = RAW24; others rejected in V1 (S-6) |
| 12 | 8 | assignment_id | opaque, nonzero |
| 20 | 8 | session_id | opaque, nonzero |
| 28 | 8 | segment_id | opaque, nonzero |
| 36 | 8 | transaction_sequence | ECG sequence; echoed at 4088 |
| 44 | 8 | first_sample_sequence | sample-frame index of first frame |
| 52 | 4 | sample_count | sample frames; 1..1,308 (1 ch) or 1..436 (3 ch) |
| 56 | 4 | payload_length | RAW24: `sample_count * channels * 3`; at most 3,924 |
| 60 | 4 | timebase_epoch | opaque u32 tick-domain id (S-9) |
| 64 | 8 | utc_anchor_seconds | Unix UTC of first sample; 0 if time invalid |
| 72 | 4 | utc_anchor_subsec_ns | 0..999,999,999 |
| 80 | 8 | monotonic_anchor_ticks | tick count of first sample |
| 84 | 3,996 | payload area | samples, then 0xFF padding |
| 4080 | 16 | trailer | section 3 |

**RAW24 payload:** each sample is 3 bytes, signed two's complement, little-endian. Three-channel data is interleaved by sample frame: `f0c0 f0c1 f0c2 f1c0 ...`. Channel order is recorded in the segment manifest.

**Continuity:** within a segment, page N+1 has `first_sample_sequence = first_sample_sequence(N) + sample_count(N)` unless a gap is recorded in the manifest. A mismatch without a recorded gap is reported as an unexplained gap; samples are never synthesized.

## 5. Metadata record header (all non-ECG types)

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | magic 'HLPG' |
| 4 | 2 | format_version 0x0001 |
| 6 | 2 | header_size = 40 |
| 8 | 1 | record_type |
| 9 | 1 | flags = 0 |
| 10 | 1 | schema_version (per record type; 1 in v1) |
| 11 | 1 | reserved = 0 |
| 12 | 8 | metadata_sequence (echoed at 4088) |
| 20 | 4 | boot_count |
| 24 | 8 | utc_seconds (0 if invalid) |
| 32 | 1 | time_quality (TimeQuality enum) |
| 33 | 1 | reserved = 0 |
| 34 | 2 | entry_count (type-specific; 0 if unused) |
| 36 | 4 | payload_length (0..4,040) |
| 40 | 4,040 | payload area, then 0xFF |
| 4080 | 16 | trailer |

### 5.1 SUPERBLOCK (0x10), in ANCHOR blocks only

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | layout_version = 1 |
| 2 | 2 | reserved |
| 4 | 8 | device_uid (nRF52840 FICR DEVICEID) |
| 12 | 4 | nand_id (manufacturer + device ID bytes as read) |
| 16 | 2 | page_size = 4096 |
| 18 | 2 | pages_per_block = 64 |
| 20 | 2 | block_count = 4096 |
| 22 | 2 | anchor_blocks = 8 |
| 24 | 2 | meta_pool_target |
| 26 | 2 | event_pool_target |
| 28 | 2 | hard_reserve_blocks |
| 30 | 2 | reserved |
| 32 | 8 | format_utc_seconds |
| 40 | 4 | format_count |
| 44 | | end (payload_length = 44) |

A boot with no valid superblock and a non-blank device must not format automatically. It must report `STORAGE_FAULT` and wait for an authorized service action. Formatting a device holding retained recordings is forbidden.

### 5.2 CHECKPOINT (0x11), META pool

A full snapshot so recovery does not have to scan every ECG page.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 8 | last_ecg_transaction_sequence |
| 8 | 4 | last_event_sequence |
| 12 | 4 | reserved |
| 16 | 8 | assignment_id |
| 24 | 8 | session_id |
| 32 | 8 | segment_id |
| 40 | 8 | next_sample_index |
| 48 | 1 | recording_state (RecordingState) |
| 49 | 1 | device_state (DeviceState) |
| 50 | 1 | lead_mode |
| 51 | 1 | storage_state (StorageState) |
| 52 | 2 | active_ecg_block (0xFFFF none) |
| 54 | 2 | active_meta_block |
| 56 | 2 | active_event_block |
| 58 | 2 | bad_block_count |
| 60 | 2 | erased_free_count |
| 62 | 2 | config_version_low16 |
| 64 | 2,048 | block_state_map: 4 bits per block; block n at byte `64 + n/2`, even n in low nibble |
| 2112 | | end (payload_length = 2,112) |

Block state values: 0 FREE_ERASED_VERIFIED, 1 ERASE_REQUIRED, 2 ECG_OPEN, 3 ECG_CLOSED_RETAINED, 4 ECG_EXPORTED_RETAINED, 5 ECG_RECLAIM_AUTHORIZED (unused in V1), 6 META, 7 EVENT, 8 ANCHOR, 9 BAD_FACTORY, 10 BAD_RUNTIME, 15 UNKNOWN. A block in state 3 or 4 is never erased in V1.

Checkpoint cadence (candidate): every ECG block close, every lifecycle transition, and at safe stop.

### 5.3 JOURNAL (0x12), META pool

`entry_count` entries of `type u8, length u8, data[length]`. Entries between checkpoints are replayed in order.

| Type | Name | Data |
|---|---|---|
| 0x01 | BLOCK_ALLOCATED | block u16, role u8 |
| 0x02 | BLOCK_CLOSED | block u16, first_seq u64, last_seq u64 |
| 0x03 | BLOCK_ERASED_VERIFIED | block u16 |
| 0x04 | BLOCK_RUNTIME_BAD | block u16, reason u8 |
| 0x05 | STATE_TRANSITION | from u8, to u8, reason u16, session_id u64, segment_id u64 |
| 0x06 | PAGE_INVALIDATED | page_address u32, reason u8 |
| 0x07 | EXPORT_VERIFIED | session_id u64, archive_id 16 B, sha256 32 B |
| 0x08 | RECLAMATION_AUTHORIZED | reserved; never written in V1 |

### 5.4 SEGMENT_MANIFEST (0x13), META pool, written at segment close

| Offset | Size | Field |
|---:|---:|---|
| 0 | 8 | assignment_id |
| 8 | 8 | session_id |
| 16 | 8 | segment_id |
| 24 | 1 | lead_mode |
| 25 | 1 | channel_count |
| 26 | 1 | encoding |
| 27 | 1 | close_reason (lifecycle reason enum) |
| 28 | 2 | sample_rate_hz = 250 |
| 30 | 3 | channel_order (ADS1293 channel id per position; 0xFF unused) |
| 33 | 1 | integrity_flags (bit0 incomplete, bit1 unexplained gap, bit2 ECC corrected seen) |
| 34 | 2 | gap_count |
| 36 | 8 | first_transaction_sequence |
| 44 | 8 | last_transaction_sequence |
| 52 | 4 | transaction_count |
| 56 | 8 | first_sample_index |
| 64 | 8 | sample_frame_count |
| 72 | 8 | start_utc_seconds |
| 80 | 4 | start_utc_subsec_ns |
| 84 | 8 | end_utc_seconds |
| 92 | 1 | time_quality |
| 93 | 1 | continuation (0 = last page of this manifest) |
| 94 | 2 | reserved |
| 96 | 16 x n | gaps: start_sample u64, length_frames u32, reason u16, reserved u16 |

At most 246 gaps per page. More gaps continue in further manifest pages with `continuation` set.

### 5.5 SESSION_SUMMARY (0x14)

assignment_id u64, session_id u64, session_state u8, export_state u8 (0 NOT_EXPORTED, 1 EXPORT_IN_PROGRESS, 2 EXPORT_VERIFIED), segment_count u16, reserved u32, start_utc u64, end_utc u64, total_sample_frames u64, then segment_ids u64 x segment_count. Written at pause/stop and after export verification.

### 5.6 CONFIGURATION (0x15)

Payload: `config_version u32`, then `entry_count` TLV entries `key u16, length u8, value`. The full current configuration is written each time (no deltas). Key registry: section 7.

### 5.7 EVENT_BATCH (0x16), EVENT pool

`entry_count` events, each stored as `entry_length u16` followed by the event in the BLE v1 event encoding (60-byte header + event data, at most 240 bytes). Events are batched in RAM. Critical events (lifecycle, storage fault, RTC fault, authorization) flush immediately before success is reported.

### 5.8 BAD_BLOCK_TABLE (0x17)

`entry_count` entries of `block u16, kind u8 (1 factory, 2 runtime), reason u8`. Written after the initial factory scan and after each runtime bad block.

## 6. Startup recovery order

1. Reset NAND; read and compare ID with the superblock.
2. Locate the newest valid SUPERBLOCK in blocks 0-7.
3. Load the newest valid CHECKPOINT, then replay newer JOURNAL entries.
4. For each ECG_OPEN block, read pages in order until the first erased page; validate each.
5. Reconcile sequences: duplicates (same sequence and CRC) are one transaction; same sequence with different content raises a storage-integrity fault.
6. Write a recovery checkpoint (only if pre-erased META capacity exists) and an event.
7. Permit recording only if storage, RTC, authorization and the other start gates pass.

Fast classification of unknown blocks reads only the first 84 bytes of page 0. Full validation always reads the full page and checks the CRC.

## 7. Configuration key registry (shared with BLE and USB)

Clinical thresholds are OPEN and are not given defaults here.

| Key | Name | Type | Access | Range / note |
|---|---|---|---|---|
| 0x0001 | lead_mode | u8 | service write, stopped only | 1; 2 only after three-lead validation |
| 0x0002 | sample_rate_hz | u16 | read-only | 250 |
| 0x0003 | channel_order | 3 x u8 | read-only | from AFE profile |
| 0x0004 | afe_profile_id | u16 | read-only | |
| 0x0010 | live_max_batch_frames | u8 | service write | 1..24 |
| 0x0011 | status_notify_interval_s | u16 | service write | 1..3600 |
| 0x0020 | storage_low_warning_percent | u8 | service write | 1..50 |
| 0x0021 | hard_reserve_blocks | u16 | read-only | set at format |
| 0x0030 | battery_thresholds | reserved | | OPEN (OQ-009) |
| 0x0031 | lead_off_thresholds | reserved | | OPEN (OQ-018) |
| 0x0040 | led_enable | u8 | service write | 0/1 |
| 0x00F0 | config_version | u32 | read-only | increments on every accepted change |

Unknown keys are rejected. A SET is all-or-nothing and is refused while recording unless the key is marked otherwise.

## 8. Event code registry (shared with BLE and USB)

| Range | Group | Codes |
|---|---|---|
| 0x01xx | Lifecycle | 0101 REC_STARTED, 0102 REC_PAUSED, 0103 REC_RESUMED, 0104 REC_STOPPED, 0105 PRESCRIPTION_EXPIRED, 0106 AUTO_RESUMED, 0107 AUTO_RESUME_BLOCKED, 0108 SEGMENT_CLOSED |
| 0x02xx | AFE / leads | 0201 LEAD_OFF, 0202 LEAD_RESTORED, 0203 AFE_COMM_FAULT, 0204 ACQUISITION_GAP, 0205 ACQUISITION_OVERRUN |
| 0x03xx | Storage | 0301 STORAGE_LOW, 0302 RESERVE_WARNING, 0303 STORAGE_FULL_STOP, 0304 STORAGE_STALL, 0305 ECC_CORRECTED, 0306 ECC_UNCORRECTABLE, 0307 RUNTIME_BAD_BLOCK, 0308 INTEGRITY_FAULT, 0309 RECOVERY_COMPLETE, 030A RECOVERY_INCOMPLETE |
| 0x04xx | Power | 0401 BATTERY_LOW, 0402 BATTERY_CRITICAL, 0403 USB_POWER_ON, 0404 USB_POWER_OFF, 0405 BROWNOUT_RESET |
| 0x05xx | Time | 0501 RTC_INVALID, 0502 TIME_CORRECTED |
| 0x06xx | Security | 0601 AUTH_FAILED, 0602 UNAUTHORIZED_COMMAND, 0603 REPLAY_REJECTED |
| 0x07xx | Export | 0701 EXPORT_STARTED, 0702 EXPORT_VERIFIED, 0703 EXPORT_CANCELLED, 0704 RECLAMATION_DENIED |
| 0x08xx | Firmware | 0801 BOOT, 0802 RESET_CAUSE, 0803 FW_UPDATE_STARTED, 0804 FW_UPDATE_RESULT |

## 9. Open items

- VERIFY factory bad-block mark location and ID bytes on the fitted part.
- TBD-SIZE META/EVENT/RESERVE pool sizes after measuring write rates.
- Approve S-1 to S-9 candidate values.
- Measure classification scan and full recovery time at the chosen SPI clock.
