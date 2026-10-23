# Hardware Blockers (WBS 0.3)

Date: 2026-10-21. Order follows the planned interface-by-interface bring-up: NAND on SPI first, then ADS1293, then USB and BLE.

| ID | Blocker | Blocks | Needed to unblock | Owner |
|---|---|---|---|---|
| HB-1 | ~~Board target not confirmed (OQ-001)~~ Resolved 2026-10-22: nice!nano-compatible, `promicro_nrf52840/nrf52840/uf2` adopted | - | - | Closed |
| HB-2 | No label-to-GPIO map | 3.2, all peripherals | Pin list (owner will provide) | Project owner |
| HB-3 | ~~NAND wiring~~ Resolved 2026-10-22 (owner-stated): P0.24 CS, P0.22 MOSI, P0.20 MISO, P0.17 CLK; WP#/HOLD# wired inactive. Verify on bench | - | - | Closed |
| HB-4 | ~~Fitted NAND part unconfirmed (OQ-003)~~ Resolved 2026-10-23: AS5F38G04SND-08LIN by ID and ONFI page | - | - | Closed |
| HB-11 | **NAND holds existing data** (3,544 blocks, likely waveform samples from earlier firmware). No program/erase until the owner decides keep / back up / erase | WBS 4.1 write tests, storage format | Owner decision | Project owner |
| HB-5 | ~~`jedec,spi-nand` support unknown (OQ-004)~~ Resolved 2026-10-21: not present in NCS v3.2.2; project-local driver needed | - | - | Closed |
| HB-6 | ~~No bench access~~ Resolved 2026-10-23: board on Claude's host; flashing via UF2 (`tools/flash_fw.sh`, 1200-baud bootloader entry). No SWD debug probe | - | - | Closed |
| HB-7 | ADS1293 wiring unknown (OQ-007) | 5.1 | AFE module and wiring | Project owner |
| HB-8 | Native USB routing: enumeration verified 2026-10-23. Custom vendor interface, throughput and host binding still untested (OQ-008) | 7.2 | WBS 7.2 bench tests | Bench |
| HB-9 | Development uses USB power (owner, 2026-10-22). Battery type for product (coin cell vs Li-Po, OQ-009) still open | Power/battery tests, 9.1 | Decision on battery; not needed for NAND bring-up | Project owner |
| HB-10 | ~~dialout group~~ Owner ran `usermod`, 2026-10-22 (active after re-login) | - | - | Closed |

Not blocked: all host-side work (WBS 1.x, 2.x).
