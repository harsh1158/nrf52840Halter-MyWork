# HALTER NAND and Metadata Storage Layout

**Document ID:** HALTER-NAND-LAYOUT-001
**Version:** 0.6 draft (supersedes v0.5 draft)
**Date:** 2026-10-23
**Status:** Candidate. Owner decisions D-1 to D-6 (section 10) applied. Changes approved baseline decisions A202/A207 and the NAND metadata journal of Storage Spec v0.4; recorded in `docs/baseline_manifest.md`. Not hardware-validated.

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

### 3.1 Capacity estimate (RAW24 with 1-byte frame sequence, 250 SPS, no events)

| Mode | Bytes/frame | Frames/page | Seconds/page | Seconds/block | Days (4,010 ECG blocks) |
|---|---|---|---|---|---|
| One channel | 4 | 1,014 | 4.056 | 259.6 | 12.0 |
| Three channel | 10 | 405 | 1.620 | 103.7 | 4.8 |

Estimates only, before runtime bad blocks and event space. Without the per-frame sequence byte, one channel would be 16.1 days (decision D-2 trades this for per-frame tracking).

## 4. Page format (ECG and EVENT pages)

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
| 30 | 2 | reserved | 0 |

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

### 4.3 Body (bytes 32 to 4087)

```
32 ............ sample frames, packed from the start
.............. 0xFF fill
4088 - 8*n .... n events (event_count), packed against the trailer
4088 .......... trailer
```

**Sample frame:** `frame_seq u8`, then one RAW24 sample per channel (3 bytes, signed, little-endian), channels in the order recorded in the session metadata. Frame size 4 bytes (one channel) or 10 bytes (three channels). `frame_seq` increments by 1 per acquired frame and wraps at 255; it continues across pages.

**Frame timestamp:** frame `k` in a page = `epoch_seconds.epoch_ms + k * 4 ms` (250 SPS nominal). Because `frame_seq` wraps every 256 frames (1.024 s) and a page holds up to 1,014 frames, the timestamp uses the frame position `k`. `frame_seq` detects skipped frames: if it does not increase by exactly 1 from one frame to the next, a gap occurred and is reported, never filled.

**Event (8 bytes):**

| Off | Size | Field |
|---:|---:|---|
| 0 | 2 | event_code (registry, v0.5 section 8) |
| 2 | 2 | time_ref: ECG page = frame index k; EVENT page = seconds after page epoch |
| 4 | 4 | data (code-specific) |

**Rules:** `32 + sample_count * frame_size + 8 * event_count <= 4088`; every byte between samples and events is 0xFF. EVENT pages hold up to 507 events.

### 4.4 Trailer (8 bytes)

| Off | Size | Field |
|---:|---:|---|
| 4088 | 2 | commit_signature `48 43` ('HC') |
| 4090 | 2 | page_sequence echo |
| 4092 | 4 | CRC-32/IEEE over bytes 0..4091 |

### 4.5 Validity

A page is accepted only if: no uncorrectable ECC; magic, version, page_type, mode valid; reserved bytes zero; length rule in 4.3 holds and fill bytes are 0xFF; signature correct; echo equals header `page_sequence`; CRC matches. All-0xFF page = erased. Anything else = invalid, never reprogrammed, reported as a gap.

## 5. Events

- **Recording:** new events are held in RAM and written in the next ECG page (about every 1.6-4.1 s). On power loss, at most one page of events is lost, the same as samples.
- **Not recording:** events are buffered in RAM and written as an EVENT page to the ring when 507 are pending, when a critical event occurs, or before `time_ref` would exceed 65,535 s.
- **Audit events** (start, stop, pause, resume, time correction, authorization, export) are also written to the ring, so they survive ECG reclamation.
- **Ring:** 4 blocks, about 129,000 events. Erasing the oldest ring block is allowed only while acquisition is stopped (A217).

## 6. Internal flash metadata (ZMS/NVS)

| Key | Record | Size | Written when |
|---|---|---|---|
| 0x01 | format: layout version, NAND ID, event ring and reserve block numbers | ~16 B | format |
| 0x02 | checkpoint: current ECG block u16, current event block u16, page_sequence u16, session_id u32, recording_state u8, lead_mode u8, frame_seq u8, flags u8 | 16 B | block close, state change |
| 0x03 | bad-block list (u16 per block) | <= 200 B | factory scan, runtime bad block |
| 0x04 | configuration (TLV registry, v0.5 section 7) | < 256 B | accepted config change |
| 0x10+n | session record: session_id, start epoch, first/last ECG block, channel order, export state | 24 B | session start/stop/export |

**Wear estimate:** at three channels a block closes every 104 s, about 830 checkpoint writes per day. Partition size to be chosen so wear stays within the internal flash endurance (10,000 cycles) for the product life; to be sized in WBS 2.x.

**Risk R-IF-1:** an internal flash page erase stalls the CPU for up to about 85 ms, about 21 samples at 250 SPS. Use Zephyr's nRF partial-erase support and measure the worst stall before use during acquisition (bench test).

## 7. Recovery after reset

1. Read the format and checkpoint records from internal flash.
2. From the checkpoint's current ECG block, read pages forward until the first erased page. Validate each page. If the block is full, continue to the next block in allocation order.
3. Resume at the first erased page. Restore `page_sequence` and `frame_seq` from the last valid page.
4. Duplicate detection: two consecutive valid pages with the same `page_sequence` and identical CRC are one page. Order is physical position, not `page_sequence` (which wraps).
5. Do the same for the event ring.
6. If internal flash metadata is missing or invalid, scan page 0 of every block to rebuild it. Every page is self-describing (session_id, epoch, page_type), so no ECG data depends on the internal flash records.

## 8. Loss budget (replaces A207 numbers; to revalidate)

Page buffer: up to 4,056 bytes. Staging while the page is being programmed must cover program plus read-back (about 10 ms measured target). At three channels (2,500 B/s with frame_seq) 32 ms is 8 frames (80 bytes). Proposed staging limit: 8 frames. Maximum unsaved data: one page + 8 frames.

## 9. Effect on other documents

- BLE ICD v0.3 and USB ICD v0.2 drafts reference v0.5 metadata records (manifests, session summary). They must be updated to this layout before WBS 1.5.
- Phone internet status needs a BLE command for the phone to report it (proposed `REPORT_PHONE_STATUS`, opcode 0x0006, 1-byte payload).
- 2-byte `page_sequence` and 4-byte `session_id`/`epoch_seconds` replace the 64-bit identifiers of the baseline; `epoch_seconds` is valid until 2106.

## 10. Owner decisions applied (2026-10-23)

| ID | Decision |
|---|---|
| D-1 | Smaller constants: 2-byte magic and 2-byte signature. |
| D-2 | 1-byte sequence per sample frame, for timestamp tracking. Cost: about 25% capacity at one channel. |
| D-3 | 2-byte page sequence; wrap accepted (tracking only). |
| D-4 | Metadata in nRF52840 internal flash; NAND holds ECG region and event ring only. |
| D-5 | Events at the end of ECG pages with `event_count` in the header; separate ring for idle and audit events. |
| D-6 | Per-page header carries motion x/y/z (16-bit each), status bits incl. optional phone internet, battery %, flash good %. |
