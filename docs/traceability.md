# Traceability (stub)

Maps requirement IDs to tests. Statuses: `PASS`, `FAIL`, `NOT RUN`. Populated as tests are written; nothing here is evidence until a result is recorded.

| Requirement / contract | Source | Test | Level (host/sim/Zephyr/hardware) | Status |
|---|---|---|---|---|
| CRC-32/IEEE check value and known vectors | Storage Spec v0.4 s6; Checklist s4 | tests/host/test_crc32_raw24.c | host | PASS (2026-10-23) |
| RAW24 encode/decode, sign extension, range | NAND v0.6 s4.3; WBS 1.3 | tests/host/test_crc32_raw24.c | host | PASS |
| Page golden vectors (1-lead, 3-lead, event) at 4 KB and 2 KB match independent generator | NAND v0.6 s4; WBS 1.2 | tests/host/test_page.c, tools/gen_page_golden.py | host | PASS |
| Page bounds: full body, event space, max events | NAND v0.6 s4.3 | tests/host/test_page.c | host | PASS |
| Reject bad magic/version/type/mode/encoding/reserved/ranges/fill/events/missed_count | NAND v0.6 s4.5 | tests/host/test_page.c | host | PASS |
| Reject CRC, signature, sequence-echo, torn page; erased page distinct | NAND v0.6 s4.5 | tests/host/test_page.c | host | PASS |
| Decoder never accepts non-round-tripping data, 2 KB and 4 KB pages (fuzz, 2.77M runs) | WBS 1.4 | tests/fuzz/fuzz_page_decode.c | host fuzz | PASS (60 s run) |
| Page size validation and NAND geometry validation | NAND v0.6 s4 | tests/host/test_page.c | host | PASS |
| NAND ECC status checked before decode | NAND v0.6 s4.5 | driver (WBS 4.1) | hardware | NOT RUN |
| NAND model: one program per page, block erase, factory bad blocks (violations counted) | WBS 2.1; Storage Spec s8, s12 | tests/host/test_nand_sim.c | sim | PASS (2026-10-23) |
| NAND model: P_FAIL/E_FAIL, ECC corrected/uncorrectable, timeout with completed/torn/not-started outcome | WBS 2.1; Storage Spec s6, s8 | tests/host/test_nand_sim.c | sim | PASS |
| NAND model: power cut during program/erase; torn page never decodes as valid (200 seeds, 2 KB and 4 KB) | WBS 2.1; NAND v0.6 s4.5 | tests/host/test_nand_sim.c | sim | PASS |
| Simulator timing model (8 MHz SPI, datasheet busy times) | WBS 2.1 | tests/host/test_nand_sim.c | sim | PASS (model only; real timing NOT RUN) |
| NAND model: pages programmed in ascending order within a block | WBS 2.1 (rule to VERIFY in datasheet) | tests/host/test_nand_sim.c | sim | PASS |
| Format, layout derivation, refuse reformat, unformatted detection | NAND v0.6 s3, s6.1; WBS 2.2 | tests/host/test_storage.c | sim | PASS (2026-10-23) |
| Append, block allocation, checkpoint every 8 block closes, recovery and continue | NAND v0.6 s6, s7; WBS 2.2 | tests/host/test_storage.c | sim | PASS |
| Factory-bad skipped; program failure retried on next page; block retired after 2 failures; retired block still recovered | Policy 4a; Storage Spec s8, s12 | tests/host/test_storage.c | sim | PASS |
| Timeout completed/not-started/torn: read-back decides, never reprogram | CLAUDE.md integrity rules | tests/host/test_storage.c | sim | PASS |
| ECC corrected counted; uncorrectable read-back consumes page | Storage Spec s6 | tests/host/test_storage.c | sim | PASS |
| Storage full -> HALTER_ERR_FULL; reserve only for safe stop; ECG blocks never erased | Policy 4d; A217 | tests/host/test_storage.c | sim | PASS |
| Event ring: sequence assignment, full while recording (no erase), oldest erased when stopped | NAND v0.6 s5 | tests/host/test_storage.c | sim | PASS |
| Internal-flash metadata lost -> rebuilt from NAND, sequences restored | Policy 4c; NAND v0.6 s7 | tests/host/test_storage.c | sim | PASS |
| NAND geometry mismatch -> mount refused, no writes | NAND v0.6 s7 | tests/host/test_storage.c | sim | PASS |
| Power cut at every NAND program/erase (torn and completed) and every internal-flash write: no violations, no invalid page accepted, no acknowledged page lost, no ECG erase, sequences continue | WBS 2.3; A126/A204/A217 | tests/host/test_power_fail.c; docs/fault_injection_report.md | sim | PASS (538 recoveries) |
| One-page + 8-frame loss budget including acquisition staging | A207 / NAND v0.6 s8 | acquisition (WBS 4.2/5.2) | hardware | NOT RUN |
| Build for verified target `promicro_nrf52840/nrf52840/uf2` (NCS v3.2.2), no warnings | WBS 3.1 | tools/build_fw.sh | Zephyr build | PASS (2026-10-23) |
| UF2 flashing, boot, USB CDC console, LED heartbeat on the dev board | WBS 3.1 | tools/flash_fw.sh; console capture | hardware | PASS (2026-10-23) |
| Portable CRC-32 check value computed on nRF52840 | WBS 1.3 on target | firmware/src/main.c self-test | hardware | PASS (2026-10-23) |
| Native USB enumerates through board connector | OQ-008 (partial) | bench | hardware | PASS (enumeration only) |
| ONFI parameter page parse, CRC-16, redundant copies | WBS 4.1; datasheet Table 11-3 | tests/host/test_onfi.c | host | PASS (2026-10-23) |
| NAND ID, ONFI CRC and geometry on the fitted chip | OQ-003; WBS 4.1 step 1 | firmware/src/nand_probe.c | hardware | PASS (2026-10-23) |
| Factory bad-block scan (read-only) | Storage Spec s12 | firmware/src/nand_probe.c | hardware | PASS: 10 blocks (4086-4095) |
| SPI NAND driver: read/program/erase/factory-bad on AS5F38G04SND, implements halter_nand_ops_t | WBS 4.1 | firmware/src/drivers/spi_nand.c, firmware/src/nand_bench.c | hardware | PASS (2026-10-23, 1152 programs, 0 errors) |
| No page programmed twice during bench (tracked per page) | CLAUDE.md integrity rules | firmware/src/nand_bench.c | hardware | PASS |
| Programming does not alter bad-block marker (spare byte 0) | Datasheet s14 | firmware/src/nand_bench.c | hardware | PASS |
| Busy-time measurement at chip level (without polling overhead) | OQ-005, OQ-019 | logic analyser | hardware | NOT RUN |
| NVS key-value store on internal storage_partition (32 KB) | NAND v0.6 s6, D-8 | firmware/src/kv_nvs.c | hardware | PASS (2026-10-23) |
| Full-chip format on hardware; factory-bad untouched | WBS 4.2 | firmware/src/storage_bench.c | hardware | PASS |
| Fill ECG region to full on hardware; full refuses writes, reserve untouched; recovery after reboots; all 261,120 pages verified | WBS 4.2; policy 4d | firmware/src/storage_bench.c | hardware | PASS |
| Page write time incl. read-back verify within 32 ms staging budget | A207 / NAND v0.6 s8 | firmware/src/storage_bench.c | hardware | PASS (max 17.1 ms; acquisition-side staging NOT RUN) |
| Recovery after real power cut (USB unplug): no acknowledged page lost, sequence continues | WBS 4.2; A126 | firmware/src/storage_bench.c | hardware | PASS (1 cut, between writes) |
| Real power cut during continuous writing (unplug): no acknowledged page lost, in-flight page only | WBS 4.2; A126 | firmware/src/storage_bench.c | hardware | PASS (2026-10-23) |
| Power cut inside the ~0.7 ms NAND program window (torn page on hardware) | WBS 4.2; A126 | needs switched-supply fixture | hardware | NOT RUN (covered in simulation, WBS 2.3) |
| ADS1293 REVID and default registers on hardware | WBS 5.1 step 1 | firmware/src/afe_probe.c | hardware | PASS after rework and pin correction (CONFIG default differs from datasheet table) |
| ADS1293 rate selection: exact rates only; 250 SPS refused; 266.67 SPS -> R2 6 / R3 16 / 3.75 ms / ADCMAX 0xF30000 | A-1, D-9; SNAS602C eq. 5, Table 8 | tests/host/test_ads1293.c | host | PASS (2026-10-24) |
| ADS1293 one-lead configuration written and read back before start; bad routing/rates rejected; registers locked while converting | WBS 5.1; SNAS602C 8.6 | tests/host/test_ads1293.c | sim | PASS |
| No-response device (REVID 0x00, like the open-joint bench board) detected; never started | WBS 5.1 | tests/host/test_ads1293.c | sim | PASS |
| DRDY masked for 6 periods after start; output rate exact over 30 s (8,800 samples) | SNAS602C MASK_DRDYB note | tests/host/test_ads1293.c | sim | PASS |
| Sample read matches generated code; code -> RAW24 lossless offset; codes above ADCMAX rejected, never clipped | D-9; CLAUDE.md integrity | tests/host/test_ads1293.c | sim | PASS |
| Late reads: DRDY count continues, overruns counted, latest sample returned (no fabrication) | D-7 | tests/host/test_ads1293.c | sim | PASS |
| Error registers: lead-off per input, out-of-range, latch/clear semantics | SNAS602C 8.3.27-28 | tests/host/test_ads1293.c | sim | PASS |
| ADS1293 driver on real device; DATA_CH1_ECG byte order | WBS 5.1 | firmware/src/afe_bench.c | hardware | PASS (2026-10-24, built-in test signals) |
| Acquisition: contiguous pages, epoch = start + position x period (D-9) | WBS 5.2; D-9 | tests/host/test_acquisition.c | host | PASS (2026-10-24) |
| Acquisition: missed samples from DRDY count -> ACQUISITION_GAP at exact frame, missed_count, gap-before-frame-0 bit | D-7 | tests/host/test_acquisition.c | host | PASS |
| Out-of-range code not stored or clipped: SAMPLE_OUT_OF_RANGE event + gap | CLAUDE.md integrity | tests/host/test_acquisition.c | host | PASS |
| Staging limit: 1 page pending + 8 frames, then HALTER_ERR_FULL (safe stop) | A207 / NAND v0.6 s8 | tests/host/test_acquisition.c | host | PASS |
| End to end: ADS1293 sim -> driver -> acquisition -> storage -> reset/recovery -> read back: 19,963 samples identical, 37 gaps explicit, positions recovered from timestamps, 0 NAND violations | WBS 5.2 | tests/host/test_acquisition.c | sim | PASS |
| Acquisition timing on target (DRDY ISR latency, PPI counter, staging under real storage timing) | WBS 5.2 | firmware | hardware | NOT RUN (HB-12) |
| Start gates: prescription verified, start-by (no grace), RTC, device checks; duration from accepted start | Product Req s4; EMB-REC-001..004 | tests/host/test_lifecycle.c | host | PASS (2026-10-24) |
| Pause closes segment; resume opens new segment same session; stop final; no restart on power return | EMB-REC-010..012 | tests/host/test_lifecycle.c | host | PASS |
| Expiry finalizes (recording, paused, while off) | EMB-REC-005, EMB-TIME-006 | tests/host/test_lifecycle.c | host | PASS |
| RTC invalid: immediate stop; authorized restore + explicit resume; expiry not extended | EMB-REC-006/007, EMB-TIME-007 | tests/host/test_lifecycle.c | host | PASS |
| Storage full, battery, critical fault holds; cause-dependent automatic resume (A108/A114/A159/A213) | A101-A118 | tests/host/test_lifecycle.c | host | PASS |
| Reset auto-resume only when recovery, RTC, expiry and checks pass; manual pause survives reset | EMB-BOOT-005 | tests/host/test_lifecycle.c | host | PASS |
| BLE disconnect/reconnect never change recording state | EMB-REC-008/009 | tests/host/test_lifecycle.c | host | PASS |
| Authorization permission enforcement (production claims) | OQ-015 | security design | - | NOT RUN (OPEN) |
| BLE codec: caps, status, live frame, command/result headers match golden vectors packed from the wire schema; MTU batching formula | BLE ICD v0.3 s3-6; schema v0.1 | tests/host/test_ble_proto.c | host | PASS (2026-10-24) |
| BLE on target: encrypted link required, pairing, capabilities, unknown opcode error, subscribe, live frames continuous with per-sample check | WBS 7.1; ICD s3, s5, s6 | tools/ble_live_test.py | hardware | PASS (2026-10-24, 30 s, 7,992 samples) |
| Live stream gap flag on dropped notifications | ICD s6.1 | firmware/src/ble_service.c | hardware | NOT RUN (no drops occurred; needs congestion test) |
| BLE with Android phone, throughput/power, reconnect behaviour | WBS 7.1; OQ-013 | - | hardware | NOT RUN |
| Production pairing/authorization (roles, claims) | OQ-015 | - | - | NOT RUN (OPEN) |
| Integrated recording control over BLE: start gates, pause/resume segments, stop final, no storage while paused | Product Req s4; EMB-REC-001..013 | tools/ble_record_test.py flow | hardware | PASS (2026-10-24) |
| Reset during recording: no automatic resume without valid time; authorized restore + explicit resume continues same session as new segment | EMB-BOOT-005, EMB-REC-007 | tools/ble_record_test.py start/after | hardware | PASS (2026-10-24) |
| Commands before state restore are refused (ERR_BUSY), never act on defaults | integrity | firmware/src/app.c | hardware | PASS (fixed race; verified by start-after-boot) |
| Repeated pairing in one boot (no bond storage) | BLE ICD s3 | tools/ble_live_test.py x3 | hardware | PASS |
| NVS garbage collection during recording (internal flash erase stall, D-8) | D-8 | - | hardware | NOT RUN (not yet prevented in firmware) |
| SHA-256 (FIPS 180-4 vectors, chunked input) | USB ICD s5 | tests/host/test_sha256.c | host | PASS (2026-10-24) |
| USB frame codec: golden frames; parser handles any chunking, two frames, garbage, header/payload CRC, oversize, version, reserved | USB ICD s3, s9 | tests/host/test_usb_proto.c | host | PASS |
| Export archive: session pages only, invalid page as GAP, missed samples counted, chunked read = prepared SHA-256, resume (backward) read identical, every sample equals generated value by timestamp-derived index | USB ICD v0.2 s4, s5 | tests/host/test_archive.c | sim | PASS |
| Archive independently verified by Python parser with the same SHA-256 | USB ICD v0.2 s4 | tools/halter_archive.py (ctest archive_python_verify) | host | PASS |
| USB export server: list sessions, begin/read/ack/finalize, interrupt + device reboot + resume from next chunk, finalize refused until all chunks acked, wrong digest -> no verification, verified only (no reclamation), changed source -> ERR_ARCHIVE_CHANGED, acquisition active -> refused, wrong transfer id / offset refused, unknown frame -> ERROR frame, garbage burst -> one error | USB ICD v0.1 s4-s7, v0.2 s3 | tests/host/test_export_server.c | sim | PASS (2026-10-24) |
| USB export on hardware: list, interrupted transfer + device reset + resume, SHA-256 match, FINALIZE -> verified (no reclamation), archive parsed independently, samples and timestamps correct | WBS 7.2; USB ICD s5, s6 | tools/usb_export.py; tools/halter_archive.py | hardware | PASS (2026-10-24, Linux) |
| USB export throughput, Windows/macOS host binding | OQ-008, OQ-014 | - | hardware | NOT RUN |
| USB export authentication | OQ-014, OQ-015 | - | - | NOT RUN (OPEN) |
| ADS1293 output rate 266.67 SPS on hardware (DRDY count) | D-9; EMB-ECG-001 | firmware/src/afe_bench.c | hardware | PASS (800 per 3 s) |
| ADS1293 real-input acquisition, lead-off detection, noise | EMB-ECG, EMB-LEAD | - | hardware | NOT RUN (no electrodes/signal source, HB-13) |
| Recording profile equations (rate, frames/page, staging, power-cut loss, capacity) | D-10 | src/app/profile.c; tests/host/test_profile.c | host | PASS |
| Acquisition staging from profile; page missed_count saturates (events exact) | D-10, D-7 | tests/host/test_acquisition.c | host | PASS |
| Profile computed on target from fitted NAND geometry | D-10 | firmware/src/app.c | hardware | PASS (2026-10-24: 1,352 frames/page, staging 8, 1,294,026 s free) |

| GET/SET_CONFIGURATION codec, validation, all-or-nothing, version check, stopped-only | D-10; BLE ICD 4.4/4.5 | src/app/config.c; tests/host/test_config.c | host | PASS |
| USB 0x10/0x11 mapping incl. persist failure leaves config unchanged | USB ICD v0.2 | tests/host/test_export_server.c | host | PASS |
| USB GET_CONFIGURATION on hardware | USB ICD v0.2 | tools/usb_export.py config | hardware | PASS (2026-10-29: defaults, version 0) |
| BLE SET period 400 SPS, record, SET refused while recording, sample count | D-10 | tools/ble_record_test.py rate | hardware | NOT RUN (needs pairing confirmation at the PC) |
