# Hardware Blockers (WBS 0.3)

Date: 2026-10-21. Order follows the planned interface-by-interface bring-up: NAND on SPI first, then ADS1293, then USB and BLE.

| ID | Blocker | Blocks | Needed to unblock | Owner |
|---|---|---|---|---|
| HB-1 | Board target not confirmed (OQ-001). Candidate `promicro_nrf52840` exists in-tree and builds | WBS 3.1 board build | Owner confirms clone matches (Nice!Nano-compatible pinout, UF2 bootloader) or provides schematic | Project owner |
| HB-2 | No label-to-GPIO map | 3.2, all peripherals | Pin list (owner will provide) | Project owner |
| HB-3 | NAND pins, CS, WP#/HOLD# handling unknown | 4.1 NAND driver | Wiring list for the single NAND | Project owner |
| HB-4 | Fitted NAND part/revision unconfirmed (OQ-003) | 4.1 | Read ID/parameter page on hardware | Bench |
| HB-5 | ~~`jedec,spi-nand` support unknown (OQ-004)~~ Resolved 2026-10-21: not present in NCS v3.2.2; project-local driver needed | - | - | Closed |
| HB-6 | No bench access / board not attached | All physical tests | Board connected; debug probe or bootloader method known | Project owner |
| HB-7 | ADS1293 wiring unknown (OQ-007) | 5.1 | AFE module and wiring | Project owner |
| HB-8 | Native USB routing unverified (OQ-008) | 7.2 | Confirm USB connector goes to nRF52840 USB D+/D- | Bench |
| HB-9 | Power source discrepancy: Li-Po on reference page vs coin cell in baseline (OQ-009) | Power tests, 9.1 | Owner decision on dev-board power; record, do not change baseline | Project owner |

Not blocked: all host-side work (WBS 1.x, 2.x).
