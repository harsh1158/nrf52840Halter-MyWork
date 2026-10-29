# HALTER NAND and Metadata Storage Layout

**Document ID:** HALTER-NAND-LAYOUT-001
**Version:** 0.6 draft (supersedes v0.5 draft)
**Date:** 2026-10-23
**Status:** Candidate. Owner decisions D-1 to D-8 (section 10) applied. Changes approved baseline decisions A202/A207 and the NAND metadata journal of Storage Spec v0.4; recorded in `docs/baseline_manifest.md`. Not hardware-validated.

## 1. Device

Alliance AS5F38G04SND-08LIN, one device on SPI (P0.24 CS, P0.22 MOSI, P0.20 MISO, P0.17 CLK). 4,096 + 256 B pages, 64 pages per block, 4,096 blocks (minimum 4,016 good). One program per page. Internal ECC on. Spare area not written by the application. Factory bad-block mark location: **VERIFY** on hardware.

## 2. Where data lives

| Data | Location | Why |
|---|---|---|
| ECG samples, motion, per-page status, events during recording | NAND, ECG region | Bulk, append-only |
| Events while not recording; audit events | NAND, event ring | Must survive ECG reclamation |
| Metadata: current block, state machine, sessions, configuration, bad blocks | nRF52840 internal flash (Zephyr ZMS/NVS) | Small, rewritable records |

## 3. NAND block map

```
Good blocks in ascending order, skipping bad blocks:
  first 4 good blocks ... EVENT ring
  next 2 good blocks ..... HARD RESERVE (pre-erased; safe-stop only)
  all remaining good ..... ECG region, allocated in ascending order, wrapping only to blocks already erased
```

Allocation is in ascending physical order, so the write order of pages is the physical order. Recovery relies on this (section 7).

### 3.1 Capacity estimate (RAW24, 250 SPS, no events)

| Mode | Bytes/frame | Frames/page | Seconds/page | Seconds/block | Days (4,010 ECG blocks) |
|---|---|---|---|---|---|
| One channel | 3 | 1,352 | 5.408 | 346.1 | 16.1 |
| Three channel | 9 | 450 | 1.800 | 115.2 | 5.3 |

Estimates only, before runtime bad blocks and event space.

## 4. Page format (ECG and EVENT pages)

**Page-size independent.** `P` is the page size from the NAND geometry (power of two, 2,048 to 16,384). The header (32 bytes) and trailer (8 bytes) are fixed; only the body size `P - 40` changes. Offsets below are shown for the fitted part (`P` = 4,096); trailer fields sit at `P - 8`. Code takes `P` as a parameter (`include/halter/flash/nand_geometry.h`); golden vectors exist for 2 KB and 4 KB pages.

All little-endian, serialized field by field.

### 4.1 Header (32 bytes)

| Off | Size | Field | Rule |
|---:|---:|---|---|
| 0 | 2 | magic | `48 50` ('HP') |
| 2 | 1 | version | 1 |
| 3 | 1 | page_type | 1 = ECG, 2 = EVENT; other values rejected |
| 4 | 1 | mode | bits 0-1 lead mode (1 one-lead, 2 three-lead); bits 4-7 encoding (1 = RAW24); others 0. EVENT page: 0 |
| 5 | 1 | status | bitfield, 4.2 |
| 6 | 1 | battery_percent | 0-100; 255 unknown |
| 7 | 1 | flash_good_percent | healthy ECG capacity remaining, 0-100; 255 unknown |
| 8 | 2 | page_sequence | increments by 1 per page written (ECG and EVENT share one counter); wraps at 65,535 |
| 10 | 2 | sample_count | frames in page; 0 for EVENT pages |
| 12 | 4 | session_id | 0 when no session |
| 16 | 4 | epoch_seconds | Unix UTC of frame 0 (ECG) or of page start (EVENT); 0 if RTC invalid |
| 20 | 2 | epoch_ms | 0-999 |
| 22 | 1 | event_count | events stored at the end of the page |
| 23 | 1 | reserved | 0 |
| 24 | 2 | accel_x | i16, motion sensor raw, at frame 0 |
| 26 | 2 | accel_y | i16 |
| 28 | 2 | accel_z | i16 |
| 30 | 2 | missed_count | samples missed by acquisition during this page (hardware count, section 4.6); 0 for EVENT pages |

### 4.2 Status bits

| Bit | Meaning |
|---|---|
| 0 | BLE connected |
| 1 | Phone internet available (valid only if bit 2 set) |
| 2 | Phone internet status known (optional; phone reports it over BLE) |
| 3 | USB power present |
| 4 | RTC valid |
| 5 | Lead-off occurred during this page |
| 6 | Gap: samples missing immediately before frame 0 |
| 7 | Reserved, 0 |

### 4.3 Body (bytes 32 to P - 9)

```
32 ............ sample frames, packed from the start
.............. 0xFF fill
P-8 - 8*n ..... n events (event_count), packed against the trailer
P-8 ........... trailer
```

**Sample frame:** one RAW24 sample per channel (3 bytes, signed, little-endian), channels in the order recorded in the session metadata. Frame size 3 bytes (one channel) or 9 bytes (three channels). No per-frame counter (D-7).

**Frame timestamp:** for frame `k` in a page, `t = epoch_seconds.epoch_ms + (k + m) * period` (period from session metadata; 3.75 ms under D-9), where `m` is the total of `missed` in ACQUISITION_GAP events of this page whose `time_ref <= k`. Missing samples are never filled in.

**Event (8 bytes):**

| Off | Size | Field |
|---:|---:|---|
| 0 | 2 | event_code (registry, v0.5 section 8) |
| 2 | 2 | time_ref: ECG page = frame index k; EVENT page = seconds after page epoch |
| 4 | 4 | data (code-specific) |

**Rules:** `32 + sample_count * frame_size + 8 * event_count <= P - 8`; every byte between samples and events is 0xFF. A page holds at most `min(255, (P - 40) / 8)` events (`event_count` is one byte): 255 at 4 KB, 251 at 2 KB. The sum of `missed` in the page's ACQUISITION_GAP events must equal `missed_count`.

### 4.4 Trailer (8 bytes)

| Off | Size | Field |
|---:|---:|---|
| 4088 | 2 | commit_signature `48 43` ('HC') |
| 4090 | 2 | page_sequence echo |
| 4092 | 4 | CRC-32/IEEE over bytes 0..4091 (in general 0..P-5) |

### 4.5 Validity

Clarifications applied in code (WBS 1.2, 2026-10-23): events are stored in ascending order ending at byte P-9 (event i at `P - 8 - 8*(n - i)`); an ECG page has `sample_count >= 1`; `battery_percent` and `flash_good_percent` must be 0-100 or 255; `epoch_ms` <= 999; ECG event `time_ref` < `sample_count`; ACQUISITION_GAP `data` >= 1 and only in ECG pages; event code 0 is invalid. Decoder checks signature/echo and CRC before field rules, so damaged pages report as integrity failures.

A page is accepted only if: no uncorrectable ECC; magic, version, page_type, mode valid; reserved bytes zero; length rule in 4.3 holds and fill bytes are 0xFF; signature correct; echo equals header `page_sequence`; CRC matches. All-0xFF page = erased. Anything else = invalid, never reprogrammed, reported as a gap.

### 4.6 Missed-sample tracking (D-7)

- The ADS1293 DRDY pin is counted in hardware: GPIOTE event on DRDY, routed by PPI to a TIMER in counter mode. The count does not depend on the CPU.
- Firmware counts samples actually read. `missed = DRDY count - samples read`, checked at every sample read.
- When `missed` increases, firmware adds an ACQUISITION_GAP event (code 0x0204) to the current page: `time_ref` = index of the first frame after the gap, `data` = number of samples missed. The page header `missed_count` is the total for the page; status bit 6 marks a gap before frame 0.
- Lost or invalid pages show as a jump in `page_sequence`.
- Exact pin assignment for DRDY is open (ADS1293 wiring, OQ-007).

## 5. Events

- **Recording:** new events are held in RAM and written in the next ECG page (about every 1.6-4.1 s). On power loss, at most one page of events is lost, the same as samples.
- **Not recording:** events are buffered in RAM and written as an EVENT page to the ring when a page's maximum (255 at 4 KB) is pending, when a critical event occurs, or before `time_ref` would exceed 65,535 s.
- **Every event is also copied to the ring** (batched in RAM, written as full EVENT pages). The ring is the event history served over BLE and USB; ECG-page events keep their exact frame position. Audit and critical events (start, stop, pause, resume, time correction, authorization, export, storage/RTC faults) flush a ring page immediately, so they survive power loss and ECG reclamation. Other ring copies may be lost on power loss; their ECG-page copy remains.
- A ring page holds events of one session only; a session change flushes the page.
- **Ring:** 4 blocks, about 65,000 events at 4 KB pages (4 x 64 x 255). (Corrected 2026-10-23: earlier text said 507 per page, but `event_count` is one byte.) Erasing the oldest ring block is allowed only while acquisition is stopped (A217).

### 5.1 EVENT page header use

EVENT pages use the common header with: `mode` 0, `sample_count` 0, `missed_count` 0, `session_id` of the events (0 if none), `epoch` of the page start. Bytes 24..27 (accel_x/accel_y in ECG pages) hold **first_event_sequence u32**; bytes 28..29 are 0.

`event_sequence` is a 32-bit counter of events written to the ring, never reset. Event `i` in a ring page has sequence `first_event_sequence + i`. BLE and USB event history use this sequence for paging.

## 6. Internal flash metadata (ZMS/NVS)

| Key | Record | Size | Written when |
|---|---|---|---|
| 0x01 | format: layout version, NAND ID, page size, spare size, pages per block, block count, event ring and reserve block numbers | ~28 B | format |
| 0x02 | checkpoint: current ECG block u16, current event block u16, page_sequence u16, recording_state u8, lead_mode u8, session_id u32, next_event_sequence u32, session_frames u32, session_missed u32, flags u16, reserved u16 | 28 B | every 8th ECG block close, every state change |
| 0x03 | bad-block list (u16 per block) | <= 200 B | factory scan, runtime bad block |
| 0x04 | configuration (TLV registry, v0.5 section 7) | < 256 B | accepted config change |
| 0x10+n | session record: session_id u32, start epoch u32, end epoch u32, first ECG block u16, last ECG block u16, lead_mode u8, channel_order 3 B, export_state u8, reserved 3 B, session_frames u32, session_missed u32 | 32 B | session start, pause/resume, stop, export |

**No internal flash erase while recording (D-8).** Flash bits can only be reset by erasing a whole 4 KB page, and an erase stalls the CPU for up to about 85 ms (about 21 samples). Therefore:
- The checkpoint is written every 8th ECG block close (every 15.4 min at three channels, 46 min at one channel) and on every state change. Recovery scans forward at most 8 blocks (512 page headers) from the checkpoint.
- Before recording starts, the store must have enough erased space for the whole recording: about 100 checkpoint writes per day at three channels, under 16 KB for a full recording including session and event bookkeeping. Proposed partition: 32 KB.
- Garbage collection (erase) runs only while recording is stopped. If the store runs short during recording, firmware performs the safe stop rather than erase.
- Measure the actual write timing on the board (bench test).

### 6.1 As implemented (WBS 2.2, `src/storage/storage.c`)

- Format record (key 0x01, 22 B): layout version, page size, pages per block, block count, ring blocks, reserve blocks. A mismatch with the fitted NAND refuses mount.
- Checkpoint (key 0x02, 28 B): version, flags (recording), current ECG block, ring slot, next page_sequence, next event sequence, 16-byte opaque lifecycle state (recording state, lead mode, session, counters; defined in WBS 6.1).
- Runtime-bad list (key 0x03): runtime-retired blocks only. Factory-bad blocks are re-read from the NAND markers at every mount, so the list cannot be lost for them.
- Layout is derived only from factory-bad blocks (first 4 good = ring, next 2 = reserve), so it can be rebuilt if internal flash is lost.
- A retired block is never written again but is still read by recovery and export.
- A block is "used" if it is retired or either of its first two pages is not erased (one consumed page at index 0 may stay erased).
- Each page is verified by read-back after program, including after a timeout. A page that fails is consumed, never reprogrammed, and the same data is written to the next page with the same page_sequence. Two failures retire the block; three failed attempts for one page stop writing (fault).
- Recovery scans forward from the checkpoint block until the next block is unused: at most about 8 blocks plus the ring.

## 7. Recovery after reset

1. Read the format and checkpoint records from internal flash. If the NAND ID or geometry read from the chip differs from the format record, **do not mount**: report a storage fault and wait for an authorized service action. A different or unknown NAND part is never written.
2. From the checkpoint's current ECG block, read pages forward (up to 8 blocks) until the first erased page. Validate each page. If a block is full, continue to the next block in allocation order.
3. Resume at the first erased page. Restore `page_sequence` from the last valid page.
4. Duplicate detection: two consecutive valid pages with the same `page_sequence` and identical CRC are one page. Order is physical position, not `page_sequence` (which wraps).
5. Do the same for the event ring.
6. If internal flash metadata is missing or invalid, scan page 0 of every block to rebuild it. Every page is self-describing (session_id, epoch, page_type), so no ECG data depends on the internal flash records.

## 8. Loss budget (replaces A207 numbers; to revalidate)

Page buffer: up to 4,056 bytes. All loss-budget numbers come from the recording profile (`include/halter/app/profile.h`, D-10), computed from lead mode, sample rate, page geometry and a storage stall budget:

| Quantity | Equation | One lead, 266.67 SPS, 4096 B page, 30 ms stall | Three lead, same |
|---|---|---|---|
| frame bytes | 3 x channels | 3 | 9 |
| data rate | frame bytes x SPS | 800 B/s | 2,400 B/s |
| frames per page | floor((P - 40) / frame bytes) | 1,352 (5,070 ms) | 450 (1,687.5 ms) |
| staging frames | ceil(stall / period) | 8 | 8 |
| maximum unsaved data at power cut | frames per page + staging | 1,360 samples (5.1 s) | 458 frames (1.72 s) |
| samples lost by a stall longer than staging | ceil(stall / period) - staging | V1 safe-stops instead | same |
| capacity (4,080 ECG blocks, no events) | blocks x 64 x frames per page x period | 1,323,878 s (15.3 days) | 440,640 s (5.1 days) |

Measured page write with read-back verify: max 17.1 ms (storage bench), inside the 30 ms default. Page `missed_count` (u16) saturates at 0xFFFF; the ACQUISITION_GAP events carry exact counts.

## 9. Effect on other documents

- BLE ICD v0.3 and USB ICD v0.2 drafts updated to this layout (2026-10-23).
- Phone internet status is reported by the phone with BLE `REPORT_PHONE_STATUS` (opcode 0x0006).
- 2-byte `page_sequence` and 4-byte `session_id`/`epoch_seconds` replace the 64-bit identifiers of the baseline; `epoch_seconds` is valid until 2106.

## 10a. Configuration key registry (shared with BLE and USB)

Clinical thresholds are OPEN and have no defaults here. Stored in internal flash key 0x04.

| Key | Name | Type | Access | Range / note |
|---|---|---|---|---|
| 0x0001 | lead_mode | u8 | service write, stopped only | 1; 2 only after three-lead validation (implemented) |
| 0x0002 | sample_period_ns | u32 | service write, stopped only (D-10) | 3,750,000 default (D-9); exact ADS1293 rate, whole us (implemented) |
| 0x0005 | afe_adcmax | u32 | read-only | 0xF30000 for R2 = 6, R3 = 16 (D-9) |
| 0x0003 | channel_order | 3 x u8 | read-only | from AFE profile |
| 0x0004 | afe_profile_id | u16 | read-only | |
| 0x0010 | live_max_batch_frames | u8 | service write | 1..24 |
| 0x0011 | status_notify_interval_s | u16 | service write | 1..3600 |
| 0x0012 | accel_enable | u8 | service write, stopped only | 0/1 |
| 0x0020 | storage_low_warning_percent | u8 | service write | 1..50 |
| 0x0030 | battery_thresholds | reserved | | OPEN (OQ-009) |
| 0x0031 | lead_off_thresholds | reserved | | OPEN (OQ-018) |
| 0x0040 | led_enable | u8 | service write | 0/1 |
| 0x00F0 | config_version | u32 | read-only | increments on every accepted change |

Unknown keys are rejected. A SET is all-or-nothing and is refused while recording unless the key says otherwise.

## 10b. Event code registry (shared with BLE and USB)

Source is given by the code's high byte. `data` meaning is per code.

| Code | Name | Severity | data |
|---|---|---|---|
| 0x0101 | REC_STARTED | INFO | reason |
| 0x0102 | REC_PAUSED | INFO | reason |
| 0x0103 | REC_RESUMED | INFO | reason |
| 0x0104 | REC_STOPPED | INFO | reason |
| 0x0105 | PRESCRIPTION_EXPIRED | WARNING | 0 |
| 0x0106 | AUTO_RESUMED | INFO | reset cause |
| 0x0107 | AUTO_RESUME_BLOCKED | WARNING | blocking condition |
| 0x0201 | LEAD_OFF | WARNING | lead bitmask |
| 0x0202 | LEAD_RESTORED | INFO | lead bitmask |
| 0x0203 | AFE_COMM_FAULT | ERROR | error code |
| 0x0204 | ACQUISITION_GAP | WARNING | samples missed |
| 0x0205 | ACQUISITION_OVERRUN | WARNING | count |
| 0x0206 | SAMPLE_OUT_OF_RANGE | WARNING | raw ADS1293 code (sample not stored; counted in the accompanying ACQUISITION_GAP) |
| 0x0301 | STORAGE_LOW | WARNING | percent left |
| 0x0302 | RESERVE_WARNING | WARNING | blocks left |
| 0x0303 | STORAGE_FULL_STOP | ERROR | 0 |
| 0x0304 | STORAGE_STALL | ERROR | ms |
| 0x0305 | ECC_CORRECTED | INFO | page address |
| 0x0306 | ECC_UNCORRECTABLE | ERROR | page address |
| 0x0307 | RUNTIME_BAD_BLOCK | WARNING | block |
| 0x0308 | INTEGRITY_FAULT | CRITICAL | page address |
| 0x0309 | RECOVERY_COMPLETE | INFO | pages scanned |
| 0x030A | RECOVERY_INCOMPLETE | CRITICAL | page address |
| 0x0401 | BATTERY_LOW | WARNING | percent |
| 0x0402 | BATTERY_CRITICAL | CRITICAL | percent |
| 0x0403 | USB_POWER_ON | INFO | 0 |
| 0x0404 | USB_POWER_OFF | INFO | 0 |
| 0x0405 | BROWNOUT_RESET | WARNING | 0 |
| 0x0501 | RTC_INVALID | CRITICAL | 0 |
| 0x0502 | TIME_CORRECTED | WARNING | signed seconds delta (clamped) |
| 0x0601 | AUTH_FAILED | WARNING | reason |
| 0x0602 | UNAUTHORIZED_COMMAND | WARNING | opcode |
| 0x0603 | REPLAY_REJECTED | WARNING | request id low 32 bits |
| 0x0701 | EXPORT_STARTED | INFO | session_id |
| 0x0702 | EXPORT_VERIFIED | INFO | session_id |
| 0x0703 | EXPORT_CANCELLED | INFO | session_id |
| 0x0704 | RECLAMATION_DENIED | INFO | session_id |
| 0x0801 | BOOT | INFO | firmware build number |
| 0x0802 | RESET_CAUSE | INFO | nRF RESETREAS |
| 0x0803 | FW_UPDATE_STARTED | INFO | 0 |
| 0x0804 | FW_UPDATE_RESULT | INFO/ERROR | result |

Source mapping: 0x01 FIRMWARE, 0x02 AFE, 0x03 STORAGE, 0x04 POWER, 0x05 FIRMWARE (time), 0x06 AUTHORIZATION, 0x07 SERVICE, 0x08 FIRMWARE.

## 10. Owner decisions applied (2026-10-23)

| ID | Decision |
|---|---|
| D-1 | Smaller constants: 2-byte magic and 2-byte signature. |
| D-2 | ~~1-byte sequence per sample frame~~ Replaced by D-7. |
| D-3 | 2-byte page sequence; wrap accepted (tracking only). |
| D-4 | Metadata in nRF52840 internal flash; NAND holds ECG region and event ring only. |
| D-5 | Events at the end of ECG pages with `event_count` in the header; separate ring for idle and audit events. |
| D-6 | Per-page header carries motion x/y/z (16-bit each), status bits incl. optional phone internet, battery %, flash good %. |
| D-7 | Missed samples tracked by hardware DRDY count; per-page `missed_count` plus ACQUISITION_GAP events at exact frame index. No per-frame counter. |
| D-8 | Internal flash checkpoint every 8th ECG block and on state changes; no internal flash erase while recording. |
| D-10 | Recording profile: lead mode, sample rate and storage stall budget are inputs; frame size, page duration, staging, power-cut loss, missed-sample limits and capacity are computed (`profile.h`). Engineering build: set at build time (Kconfig `HALTER_LEAD_MODE`, `HALTER_SAMPLE_RATE_NUM/DEN`, `HALTER_STORAGE_STALL_US`); rate must be an exact ADS1293 rate with a whole-microsecond period. Each session record stores its period (bytes 30-31; 0 = 3,750 us). Runtime change: keys 0x0001/0x0002 over BLE 0x0031 / USB 0x11, refused while a session is active (recording, paused or interrupted); persisted in internal flash key 0x0004 (12 B: format 1, lead_mode, reserved u16, config_version u32, period_ns u32) before it takes effect; Kconfig values are the defaults when no record exists. Owner request 2026-10-24. |
| D-9 | ECG rate 266.67 SPS (ADS1293 R2 = 6, R3 = 16 at 4.096 MHz crystal); sample period 3,750,000 ns is a session parameter. Frame timestamp = page epoch + (k + missed) x period. Stored RAW24 = ADS1293 code - ADCMAX/2 (lossless offset; ADCMAX recorded per session). Owner 2026-10-24. |
