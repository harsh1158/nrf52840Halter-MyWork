# Hardware Evidence Register (WBS 0.3)

Date: 2026-10-21, updated 2026-10-23. Status: draft for review. First bench session 2026-10-23 (board on Claude's host via USB).

Evidence levels: **Verified** (measured or read from the device/schematic), **Owner-stated** (project owner told us; not yet checked), **Doc** (public page or datasheet, not tied to the fitted part), **Unknown**.

## 1. Development board

| Item | Value | Level | Source |
|---|---|---|---|
| Board | nice!nano-compatible nRF52840 ProMicro; enumerates as USB `239a:00b3` "Adafruit nice!nano" | Owner-stated | Owner `lsusb` output, 2026-10-22 (Claude's host showed no board attached) |
| Reference page | https://docs.cirkitdesigner.com/component/e9b8dcef-d1fb-4a4d-bd41-64945332dd64/nrf52840-promicro | Doc | Cirkit Designer component page |
| Vendor / manufacturer | Not stated on reference page | Unknown | |
| Board revision | Not stated | Unknown | |
| Schematic | None available | Unknown | |
| MCU | nRF52840 (1 MB flash, 256 KB RAM, 64 MHz) | Doc | Reference page |
| Native USB | Connector routed to nRF52840 USBD: HALTER Zephyr app enumerates as CDC ACM (`2fe3:0004`) through it | **Verified** 2026-10-23 | Bench: Zephyr USB device stack, `/dev/ttyACM0`. Enumeration only; throughput and custom vendor interface not yet tested (OQ-008 partly closed) |
| Exposed interfaces (labels) | TXO/RXI, SCK/MOSI/MISO, SDA/SCL, RST, 18 digital, A0-A5 | Doc | Reference page |
| Label-to-GPIO (P0.xx/P1.xx) map | Not given | Unknown | Owner will provide pins later |
| Power | USB-powered for development | Owner-stated, 2026-10-22 | Battery operation and coin-cell vs Li-Po still open (OQ-009); no battery measurements possible on USB power |
| Bootloader | UF2 Bootloader 0.6.0 (nrfx 2.0.0, tinyusb 0.10.1), Model nice!nano, Board-ID nRF52840-nicenano, SoftDevice S140 6.1.1, dated Jun 19 2021; USB ID `239a:00b3` | **Verified** 2026-10-23 | `INFO_UF2.TXT` on the NICENANO drive. Owner decision: keep UF2 (2026-10-23) |
| Zephyr board target | `promicro_nrf52840/nrf52840/uf2` (in-tree, NCS v3.2.2, Nice!Nano-based); app linked at 0x26000 after S140 6.1.1 | **Verified** 2026-10-23: HALTER app flashed via UF2, boots, console, LED, on-target CRC self-test PASS | Adopted for WBS 3.1. Board DTS enables uart0, i2c0, i2c1, spi2, usbd and an LED on P0.15; HALTER overlay must override spi2 pins and disable unused buses |
| Debug access (SWD pads) | Not stated | Unknown | |

## 2. NAND

| Item | Value | Level | Source |
|---|---|---|---|
| Device count | 1 | Owner-stated | Owner, 2026-10-21 |
| Bus | SPI | Owner-stated | Owner, 2026-10-21 |
| Part | Alliance AS5F38G04SND-08LIN (candidate) | Doc | Baseline Hardware Feasibility Report v0.2 |
| Fitted part / revision | Alliance AS5F38G04SND-08LIN: READ ID MID 0x52, DID 0x2D; ONFI parameter page "ALLIANCE / AS5F38G04SND-08LIN", CRC valid | **Verified** 2026-10-23 | Bench probe (`firmware/src/nand_probe.c`), read-only (OQ-003 closed for part/ID) |
| Geometry (from chip) | 4096+256 B/page, 64 pages/block, 4096 blocks, max 80 bad, 1 program/page, ECC 8 bits; equals `HALTER_NAND_GEOMETRY_AS5F38G04SND` | **Verified** 2026-10-23 | ONFI parameter page |
| Power-on feature registers | A0=0x38 (all blocks locked), B0=0x10 (internal ECC on), C0=0x00 | **Verified** 2026-10-23 | Matches datasheet defaults |
| SPI link | SPIM2, P0.17 SCK / P0.22 MOSI / P0.20 MISO / P0.24 CS#, 8 MHz, mode 0: correct | **Verified** 2026-10-23 | ID and CRC-valid parameter page read |
| Timing at 8 MHz | Page read to cache incl. status polling 396 us; 4096 B cache transfer 4241 us; ONFI tPROG 700 us, tBERS 3000 us | Measured 2026-10-23 | **Discrepancy:** chip parameter page reports tR = 40 us; datasheet Table 11-3 shows 140 us (8Ch). Use datasheet AC table (tRD 140 us typ) as design value until clarified |
| Factory bad blocks | 10: blocks 4086-4095 (marker 0x00, main area 0x00, matches datasheet "all 00h" mark). Within limit of 80 | **Verified (marker read)** 2026-10-23 | Contiguous at the end of the device: unusual for factory defects; may also have been marked by earlier software. Treated as bad either way. Must be preserved before any erase |
| Existing content | **Device is not blank.** 3,544 of 4,086 good blocks have data in page 0, from block 0 to about 3,500. Content: raw little-endian 16-bit values in a slowly varying range, no page header; looks like waveform samples from earlier firmware, possibly ECG | **Verified** 2026-10-23 | **Not erased. Owner decision required** before any program/erase. Content not copied off the device or committed |
| In-order page programming | Not stated in datasheet Rev 3.2 | Doc | Kept as a conservative HALTER rule |
| Storage engine on hardware (WBS 4.2) | Full-chip format of 4,086 good blocks in 12.7 s, no erase failures; layout ring 0-3, reserve 4-5, ECG 6-4085. Engine wrote until the ECG region was full (refused further ECG writes, reserve untouched). After repeated reboots, recovery plus a full verify walk found **261,120 valid pages (all 4,080 ECG blocks), 0 invalid, 0 errors**, every page with the expected tag and sample data. Max write time per page incl. read-back verify 17.1 ms | **Verified** 2026-10-23 | `firmware/src/storage_bench.c`; full walk took 31 min at 8 MHz. Found and fixed: `ecg_full` not set when recovery placed the cursor in the reserve |
| Real power cut (USB unplug) during phase C writing | Clean re-run: format 13.8 s; phase A 586 pages, self-reboot; phase B recovery to block 15 page 10, 786 pages verified. Unplug after 57 further pages: next boot recovered to block 19 page 11, **843 valid, 0 invalid, 0 errors**, then wrote 512 more (max 13.1 ms/page) | **Verified** 2026-10-23 | Cut most likely fell in the 100 ms pause between writes, so no torn page was produced: mid-program cut on hardware **not yet demonstrated** (covered in simulation, WBS 2.3) |
| Real power cut during continuous writing | Phase C writing back-to-back (13 ms/page). Unplug after 474 pages: next boot mount 6.4 s, cursor block 34 page 37, **1,829 valid, 0 invalid, 0 errors**, sequence continued at 1,829; then 4,000 more pages written without error (max 13.4 ms/page) | **Verified** 2026-10-23 | The page in flight was not acknowledged and is the only data lost, as designed. No torn page resulted: the NAND program-busy window is about 0.7 ms of each 13 ms write cycle (about 5% chance per cut); the rest is SPI transfer, encode and read-back, which leave the target page erased. A guaranteed torn program on hardware needs a switched NAND supply fixture |
| BLE (WBS 7.1 bring-up) | HALTER GATT service advertises as "HALTER"; PC (BlueZ, bleak) pairs Just Works, link encrypted (level 2), ATT MTU 247; capabilities read correct (sample_period_us 3750); unknown opcode -> ERR_UNKNOWN_OPCODE; subscribe -> 24 frames/notification; 30 s live: 333 notifications, 7,992 samples all equal to the engineering test signal, packet sequence continuous, 0 gaps, 0 drops, about 267 SPS | **Verified** 2026-10-24 | `tools/ble_live_test.py`. Live data is a test signal, not ECG (HB-12). Found: `BT_SMP_SC_ONLY` forces MITM pairing, impossible without a display/keypad; removed. Phone/Android not yet tested |
| Integrated recording flow over BLE (WBS 6.1/5.2/7.1 on target) | Test-signal source -> acquisition -> storage worker -> NAND; lifecycle restored from checkpoint. `flow`: START refused without time (RTC_INVALID); SET_TIME; START; live while recording; PAUSE with 0 samples stored while paused; RESUME = new segment; STOP after about 25 s = 6,790-6,801 samples; START after STOP refused. `start`/reset/`after`: after a reset during recording the device is not recording (hold RESET+RTC_INVALID, events SEGMENT_CLOSED, RTC_INVALID), RESUME refused until time restored, restore alone does not resume, explicit RESUME continues the same session as a new segment | **Verified** 2026-10-24 | `tools/ble_record_test.py`. Engineering stand-ins: test prescription, all-permission test authorization, test signal, time only via SET_TIME (no RTC). Found and fixed on hardware: (1) `BT_SMP_ENFORCE_MITM` (default y) rejects Just Works when the PC asks for MITM; (2) bonding without bond storage refuses a second pairing in the same boot (error 4) -> `BT_BONDABLE=n` until bond storage is designed; (3) BLE advertised about 4 s before storage/lifecycle were restored -> app starts first, commands return ERR_BUSY until ready |
| USB export (WBS 7.2) | Composite device (CDC console + HALTER vendor interface, class 255 subclass 0x48, bulk EP 0x83 IN / 0x02 OUT, Full Speed). Linux, libusb/pyusb: list shows session 6; export interrupted after chunk 0, board reset, resume from chunk 1 with same archive id; 20,902-byte archive, SHA-256 7d51fefa...9e matched; FINALIZE match -> session record export VERIFIED and EXPORT_VERIFIED event (no deletion). Independent parser: 7 pages, 6,790 samples, 0 missed, 0 invalid, 6 ring events (start, segment closed, pause, resume, segment closed, stop); all 6,790 samples equal the engineering test signal; page timestamps continuous within segments (+0 ms) and +3,272 ms across the pause | **Verified** 2026-10-24 | `tools/usb_export.py`, `tools/halter_archive.py`. Requires udev rule `tools/udev/70-halter.rules` (first version named 99- ran after the uaccess step and did not grant access). Engineering VID/PID; no authentication (OPEN); Windows binding and throughput not tested |
| ADS1293 on hardware (WBS 5.1) | With corrected pins: REVID 0x01; 10 of 11 power-on defaults match (CONFIG reads 0x00, datasheet table says 0x02 = standby: datasheet discrepancy, harmless as the driver writes CONFIG). Built-in test signals at 266.67 SPS (R2 6, R3 16): DRDY 800 per 3,000 ms; zero +47 codes (noise about 100 p-p); positive +2,346,545 vs nominal +2,322,432 (+1.04 %); negative -2,345,648 (+1.00 %); symmetry 0.03 %. Byte order, sign and RAW24 offset mapping confirmed. ERROR_STATUS 0x13 (CH1ERR, RLDRAIL, CMOR) with floating inputs, expected without electrodes | **Verified** 2026-10-24 | `firmware/src/afe_bench.c` (self-test criteria: magnitude +/-5 %, zero +/-2000 codes, symmetry 0.5 %; datasheet gives no VTEST accuracy). Not yet: real inputs, lead-off, noise with electrodes (HB-13) |
| Existing-content decision | Owner: not needed, may be erased (2026-10-23) | Owner-stated | Bench test erased only blocks 4080-4085 so far |
| Driver bench (WBS 4.1) | 3 cycles x 6 blocks (4080-4085) x 64 pages: 1152 programs, 2304 reads, 24 erases; every page read back byte-identical and decodes as a valid HALTER page; erased pages all 0xFF with ECC OK; ECC corrected 0; spare byte 0 stays 0xFF after programming (no false bad blocks; rescan still 10) | **Verified** 2026-10-23 | `firmware/src/nand_bench.c`, built with `-DCONFIG_HALTER_NAND_BENCH=y`; blocks left erased, block lock restored |
| Busy times at 8 MHz (incl. status polling overhead) | Max observed: read 823 us, program 823 us, erase 2746 us | Measured 2026-10-23 | Includes SPI polling and scheduling overhead, so not a direct chip measurement. Program max exceeds datasheet tPROG 700 us by the polling overhead; finer timing (GPIO + logic analyser) needed before using these as limits. Well inside the 32 ms staging window |
| WP# / HOLD# | Not connected to MCU; wired to inactive level at the NAND | Owner-stated, 2026-10-22 | Driver must not rely on HOLD/WP control and must not use quad mode |
| Geometry (datasheet Rev 3.2) | 4096 + 256 B/page, 64 pages/block, 4096 blocks, min 4016 valid | Doc | Datasheet via feasibility report |
| Pins | CS 24, MOSI 22, MISO 20, CLK 17 (owner numbering). P0.24 / P0.22 / P0.20 / P0.17 (owner accepted this reading, 2026-10-22). Hardware check on first bring-up | Owner-stated, 2026-10-22 | Differs from board DTS spi2 defaults (P1.01/P1.02/P1.07); overlay required |
| SPI instance and clock | Not chosen; start 8 MHz per baseline | Unknown | |
| Supply / decoupling | Not provided | Unknown | |

Consequence of one device: the per-device capacity in the feasibility report (~15.6 days one-channel, ~5.2 days three-channel, before reserves) is the system capacity. 30-day retention is not a V1 gate, so this is not a blocker.

## 3. ADS1293 AFE

| Item | Value | Level |
|---|---|---|
| Board / module | One ADS1293 module (owner) | Owner-stated |
| SPI bus | Own bus, SPIM1: SCLK P1.01, SDI/MOSI **P1.00**, SDO/MISO P1.02, CSB P1.06 | Owner-corrected 2026-10-24 (earlier statements: DRDY on P0.22; then MOSI P1.04, DRDY P1.11, RST P0.02. Firmware used the P1.04/P1.11/P0.02 mapping until the correction, so P0.02 (actually DRDYB, a chip output) was driven by the MCU during those boots) |
| DRDYB / RSTB / ALARMB | DRDYB **P0.02**, RSTB **P1.11**, ALARMB not wired (error registers polled over SPI) | Owner-corrected 2026-10-24 |
| Clock source | 4.096 MHz crystal marked "4096 KSS 8ET" on the module, so XTAL1/XTAL2 internal oscillator (OSC_CN SHDN_OSC = 0) | Owner-stated marking; confirm by clock start and DRDY rate in WBS 5.1 step 2 |
| Electrode wiring / lead mode | One-lead first (baseline) | Doc |

## 4. Other peripherals mentioned in baseline

RTC, LIS3DHTR accelerometer, LEDs: mentioned in feasibility report section 6. Presence on this build: Unknown.

## 5. Power

Battery type (CR2450/CR2477 vs Li-Po), regulator and brown-out behavior: Unknown (OQ-009). The reference page mentions Li-Po input, which differs from the baseline's coin-cell candidates; recorded as a discrepancy to resolve, not a decision.
