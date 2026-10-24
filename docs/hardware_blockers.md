# Hardware Blockers (WBS 0.3)

Date: 2026-10-21. Order follows the planned interface-by-interface bring-up: NAND on SPI first, then ADS1293, then USB and BLE.

| ID | Blocker | Blocks | Needed to unblock | Owner |
|---|---|---|---|---|
| HB-1 | ~~Board target not confirmed (OQ-001)~~ Resolved 2026-10-22: nice!nano-compatible, `promicro_nrf52840/nrf52840/uf2` adopted | - | - | Closed |
| HB-2 | No label-to-GPIO map | 3.2, all peripherals | Pin list (owner will provide) | Project owner |
| HB-3 | ~~NAND wiring~~ Resolved 2026-10-22 (owner-stated): P0.24 CS, P0.22 MOSI, P0.20 MISO, P0.17 CLK; WP#/HOLD# wired inactive. Verify on bench | - | - | Closed |
| HB-4 | ~~Fitted NAND part unconfirmed (OQ-003)~~ Resolved 2026-10-23: AS5F38G04SND-08LIN by ID and ONFI page | - | - | Closed |
| HB-11 | ~~NAND holds existing data~~ Resolved 2026-10-23: owner states the data is not needed; erase authorized. Factory bad-block list (4086-4095) recorded before any erase | - | - | Closed |
| HB-5 | ~~`jedec,spi-nand` support unknown (OQ-004)~~ Resolved 2026-10-21: not present in NCS v3.2.2; project-local driver needed | - | - | Closed |
| HB-6 | ~~No bench access~~ Resolved 2026-10-23: board on Claude's host; flashing via UF2 (`tools/flash_fw.sh`, 1200-baud bootloader entry). No SWD debug probe | - | - | Closed |
| HB-7 | ~~ADS1293 wiring unknown~~ Pins owner-stated 2026-10-24 (see hardware_evidence.md) | - | - | Closed |
| HB-12 | ~~ADS1293 does not respond~~ Resolved 2026-10-24: dry joint reworked and firmware pins corrected (MOSI P1.00, DRDYB P0.02, RSTB P1.11); REVID 0x01, test signals verified. Original: REVID 0x00. MOSI joint reworked by owner; still no response. Diagnostics after rework: DRDYB (P1.11) follows MCU pull-up/pull-down (not driven), all SPI reads 00 at 125 kHz/1 MHz in modes 0 and 3, also after a fresh reset and 50 ms wait. Points to power (VDD/VDDIO/GND), RSTB not released at the chip, or pin mapping | WBS 5.1 hardware steps | Measure VDD/VDDIO and RSTB on the module; verify pin mapping and SCLK/MISO/CSB/DRDYB continuity | Hardware team |
| HB-13 | No ECG signal source or simulator on the bench; no electrodes | WBS 5.1 signal tests, 5.2 hardware timing | Signal source/simulator; electrode use is a separate decision | Project owner |
| HB-8 | ~~Native USB routing~~ Custom vendor interface export verified on Linux 2026-10-24. Open: throughput measurement, Windows (WinUSB/MS OS descriptors) and macOS binding, product VID/PID | 7.2 remainder | Bench | Bench |
| HB-9 | Development uses USB power (owner, 2026-10-22). Battery type for product (coin cell vs Li-Po, OQ-009) still open | Power/battery tests, 9.1 | Decision on battery; not needed for NAND bring-up | Project owner |
| HB-10 | ~~dialout group~~ Owner ran `usermod`, 2026-10-22 (active after re-login) | - | - | Closed |

Not blocked: all host-side work (WBS 1.x, 2.x).
