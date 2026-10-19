# HALTER Hardware Feasibility Report

**Version:** 0.2\
**Status:** Preliminary; hardware verification required\
**Date:** 2026-10-19

## 1. Selected baseline

-   MCU: Nordic nRF52840.
-   ECG AFE: Texas Instruments ADS1293.
-   Storage: Alliance Memory AS5F38G04SND-08LIN, 8-Gbit serial NAND.
-   RTOS/SDK: nRF Connect SDK v3.2.2 / Zephyr 4.2.99.
-   Acquisition target: 250 samples/second/channel; one-lead first,
    three-lead subject to hardware/clinical validation.
-   NAND interface: standard SPI (SPIM), dedicated bus for NAND and
    separate bus for ADS1293, subject to final pin/peripheral
    allocation.
-   USB export: custom service protocol over nRF52840 native USB Full
    Speed, subject to board routing verification.

## 2. NAND datasheet findings

Official source:
https://www.alliancememory.com/wp-content/uploads/AllianceMemory_AS5F_QSPI_NAND_Flash_3V-1Gb-8Gb_1p8V-2Gb-4Gb-8Gb_Ver3.2_Jan2026.pdf

For AS5F38G04SND-08LIN, Rev. 3.2 (Jan 2026) lists:

-   8 Gbit nominal capacity.
-   4,096 bytes main area + 256 bytes spare/OOB per page.
-   64 pages per erase block.
-   4,096 total blocks.
-   Minimum 4,016 valid blocks; factory bad-block markers must be
    checked before any program/erase.
-   One program per page in the parameter page; partial-page programming
    attributes are 0.
-   Internal ECC, with status indicating no error, corrected error, or
    uncorrectable error.
-   Up to 120 MHz listed for the 3.3 V interface; the nRF52840 SPI
    peripheral/board configuration determines the actual usable clock.
-   Typical page program 600 μs; parameter page lists maximum
    page-program time of 700 μs for this configuration.
-   Page-read time up to 140 μs for 4 KB; typical block erase 3 ms and
    parameter-page maximum 3 ms for this configuration.

These values must be verified against the actual fitted part's
identification/parameter page and datasheet revision. The spare area
contains ECC-related and reserved fields; do not use it for arbitrary
application metadata.

## 3. Transaction and timing implications

The one-program-per-page rule prevents programming a data page and later
adding a commit marker to that same page. HALTER's candidate format
embeds the commit signature and CRC in the single page-program
operation. A page is acknowledged only after status and read-back
validation. Recovery may accept a page that is fully valid even if
firmware reset before acknowledgement.

At 8 MHz, transferring 4,096 bytes over SPI takes approximately 4.1 ms
per direction before command overhead. Page program plus read-back
verification is expected to be roughly 9--10 ms plus software/scheduling
overhead. The storage design has a 72-byte staging window, equal to 32
ms at 2,250 bytes/s; normal operation must complete within this window,
and the firmware must stop safely if it is threatened.

## 4. Capacity calculation

Minimum valid blocks: 4,016. Pages per block: 64. Pages available at the
datasheet minimum: 257,024.

Candidate record limits raw-equivalent ECG payload to 3,924 bytes per
page. The theoretical sample payload before metadata regions, runtime
bad blocks, compaction reserve, event logs, and other overhead is:

**257,024 × 3,924 = 1,008,562,176 bytes.**

At 250 SPS and 3 bytes/sample/channel:

  -----------------------------------------------------------------------
  Mode               Raw input rate         30-day raw        Theoretical
                                           requirement   retention before
                                                         further reserves
  -------------- ------------------ ------------------ ------------------
  One channel               750 B/s           1.944 GB        \~15.6 days

  Three channels          2,250 B/s           5.832 GB         \~5.2 days
  -----------------------------------------------------------------------

This is a per-device calculation. Confirm the actual number of NAND
devices in the BOM before finalizing the system capacity calculation.
Thirty-day retention is not a V1 hard requirement. The single-device
RAW24 baseline does not achieve 30 days; treat this as a future capacity
objective. Lossless-compression benefit must be measured on representative
data and must not be assumed.

## 5. MCU, SDK, and driver implications

The nRF52840 provides native USB Full Speed and sufficient standard SPI
capability for the expected ECG input rate, but actual board routing,
SPI instance, pins, and timing must be checked. Start with a
conservative 8 MHz SPI configuration until the chosen instance and board
are verified.

The generic upstream `jedec,spi-nand` driver appears in Zephyr 4.4
release notes, while this project baseline is NCS v3.2.2 / Zephyr
4.2.99. Do not assume it exists in the installed tree. Implement a
project-local driver using the Zephyr SPI API unless the exact SDK
source audit proves compatible driver support is available.

NCS v3.2.2 release notes:
https://nrfconnectdocs.nordicsemi.com/ncs/latest/nrf/releases_and_maturity/releases/release-notes-3.2.2.html\
Zephyr 4.4 release notes:
https://github.com/zephyrproject-rtos/zephyr/blob/main/doc/releases/release-notes-4.4.rst

## 6. P0 hardware verification tasks

1.  Confirm exact Zephyr board target for the nRF52840 Pro Micro variant
    and inspect the schematic/pinout.
2.  Confirm the number of NAND devices and chip-select arrangement in
    the intended hardware BOM.
3.  Verify separate SPI buses and all conflicts with ADS1293, RTC,
    LIS3DHTR, LEDs, debug, and USB.
4.  Read the actual NAND ID/parameter page and test
    program/read/erase/ECC/bad-block behavior.
5.  Measure page program plus read-back verification and block erase at
    the chosen SPI clock.
6.  Validate the 72-byte staging/one-page-equivalent loss budget under
    fault injection.
7.  Verify native USB routing and host transfer behavior.
8.  Measure battery/rail behavior, voltage sag, and safe-stop margin.
9.  Future work: benchmark RAW24 and candidate lossless encodings; preserve exact round-trip and RAW24 fallback.

## 7. Conclusion

The nRF52840 + ADS1293 + Alliance NAND baseline is plausible for a
one-lead-first prototype, subject to the above checks. The storage
driver and format require device-specific work. Three-lead acquisition,
future retention improvements, final power budget, and production USB integration
remain feasibility items rather than proven capabilities.
