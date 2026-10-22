# Hardware Blockers (WBS 0.3)

Date: 2026-10-21. Order follows the planned interface-by-interface bring-up: NAND on SPI first, then ADS1293, then USB and BLE.

| ID | Blocker | Blocks | Needed to unblock | Owner |
|---|---|---|---|---|
| HB-1 | ~~Board target not confirmed (OQ-001)~~ Resolved 2026-10-22: nice!nano-compatible, `promicro_nrf52840/nrf52840/uf2` adopted | - | - | Closed |
| HB-2 | No label-to-GPIO map | 3.2, all peripherals | Pin list (owner will provide) | Project owner |
| HB-3 | NAND pins given (CS 24, MOSI 22, MISO 20, CLK 17); GPIO port and WP#/HOLD# pin state on the module unconfirmed | 4.1 NAND driver | Confirm P0.xx; confirm WP#/HOLD# tied high or pulled up at the NAND | Project owner |
| HB-4 | Fitted NAND part/revision unconfirmed (OQ-003) | 4.1 | Read ID/parameter page on hardware | Bench |
| HB-5 | ~~`jedec,spi-nand` support unknown (OQ-004)~~ Resolved 2026-10-21: not present in NCS v3.2.2; project-local driver needed | - | - | Closed |
| HB-6 | No bench access / board not attached | All physical tests | Board connected; debug probe or bootloader method known | Project owner |
| HB-7 | ADS1293 wiring unknown (OQ-007) | 5.1 | AFE module and wiring | Project owner |
| HB-8 | Native USB routing unverified (OQ-008) | 7.2 | Confirm USB connector goes to nRF52840 USB D+/D- | Bench |
| HB-9 | Development uses USB power (owner, 2026-10-22). Battery type for product (coin cell vs Li-Po, OQ-009) still open | Power/battery tests, 9.1 | Decision on battery; not needed for NAND bring-up | Project owner |
| HB-10 | User not in `dialout` group (sudo needs a password) | Serial console | Owner runs `sudo usermod -aG dialout $USER`, then logs out and back in | Project owner |

Not blocked: all host-side work (WBS 1.x, 2.x).
