# Hardware Evidence Register (WBS 0.3)

Date: 2026-10-21. Status: draft for review. Hardware tests: NOT RUN (no board available to Claude).

Evidence levels: **Verified** (measured or read from the device/schematic), **Owner-stated** (project owner told us; not yet checked), **Doc** (public page or datasheet, not tied to the fitted part), **Unknown**.

## 1. Development board

| Item | Value | Level | Source |
|---|---|---|---|
| Board | "nRF52840 ProMicro" (Pro Micro form-factor clone) | Owner-stated | Owner, 2026-10-21 |
| Reference page | https://docs.cirkitdesigner.com/component/e9b8dcef-d1fb-4a4d-bd41-64945332dd64/nrf52840-promicro | Doc | Cirkit Designer component page |
| Vendor / manufacturer | Not stated on reference page | Unknown | |
| Board revision | Not stated | Unknown | |
| Schematic | None available | Unknown | |
| MCU | nRF52840 (1 MB flash, 256 KB RAM, 64 MHz) | Doc | Reference page |
| Native USB | "Native USB support"; connector type not stated | Doc | Reference page. Routing to the MCU's USB D+/D- not verified (OQ-008) |
| Exposed interfaces (labels) | TXO/RXI, SCK/MOSI/MISO, SDA/SCL, RST, 18 digital, A0-A5 | Doc | Reference page |
| Label-to-GPIO (P0.xx/P1.xx) map | Not given | Unknown | Owner will provide pins later |
| Power | 5 V via USB, or 3.7 V Li-Po; 3V3 regulated output; VUSB pin | Doc | Reference page. No charger details |
| Bootloader | Not stated | Unknown | Many ProMicro clones ship a UF2 bootloader; not assumed |
| Zephyr board target | Candidate: in-tree `promicro_nrf52840/nrf52840[/uf2]` (NCS v3.2.2), described as a Nice!Nano-based board type | Doc | Builds pass (environment audit section 3). Not adopted until owner confirms the clone and bootloader |
| Debug access (SWD pads) | Not stated | Unknown | |

## 2. NAND

| Item | Value | Level | Source |
|---|---|---|---|
| Device count | 1 | Owner-stated | Owner, 2026-10-21 |
| Bus | SPI | Owner-stated | Owner, 2026-10-21 |
| Part | Alliance AS5F38G04SND-08LIN (candidate) | Doc | Baseline Hardware Feasibility Report v0.2 |
| Fitted part / revision | Not confirmed | Unknown | Read JEDEC ID and parameter page on hardware (OQ-003) |
| Geometry (datasheet Rev 3.2) | 4096 + 256 B/page, 64 pages/block, 4096 blocks, min 4016 valid | Doc | Datasheet via feasibility report |
| Pins (SCK/MOSI/MISO/CS, WP#, HOLD#) | Not provided | Unknown | Owner to provide |
| SPI instance and clock | Not chosen; start 8 MHz per baseline | Unknown | |
| Supply / decoupling | Not provided | Unknown | |

Consequence of one device: the per-device capacity in the feasibility report (~15.6 days one-channel, ~5.2 days three-channel, before reserves) is the system capacity. 30-day retention is not a V1 gate, so this is not a blocker.

## 3. ADS1293 AFE

| Item | Value | Level |
|---|---|---|
| Board / module | Not provided | Unknown |
| SPI bus (baseline: separate from NAND) | Not provided | Unknown |
| CS, DRDY, ALARM, CLK source | Not provided | Unknown |
| Electrode wiring / lead mode | One-lead first (baseline) | Doc |

## 4. Other peripherals mentioned in baseline

RTC, LIS3DHTR accelerometer, LEDs: mentioned in feasibility report section 6. Presence on this build: Unknown.

## 5. Power

Battery type (CR2450/CR2477 vs Li-Po), regulator and brown-out behavior: Unknown (OQ-009). The reference page mentions Li-Po input, which differs from the baseline's coin-cell candidates; recorded as a discrepancy to resolve, not a decision.
