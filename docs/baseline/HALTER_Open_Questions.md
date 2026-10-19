# HALTER Open Questions and Validation Register

**Version:** 0.3\
**Status:** Active --- open items are not confirmed requirements

## P0 --- Required before physical hardware integration

  ----------------------------------------------------------------------
  ID                     Open item              Required action
  ---------------------- ---------------------- ------------------------
  OQ-001                 Exact Zephyr board     Identify exact board
                         target and pin map for revision, inspect
                         the selected nRF52840  schematic/pinout,
                         Pro Micro variant      confirm native USB
                                                routing and
                                                SPI/DRDY/RTC/sensor pin
                                                allocation. Do not
                                                guess.

  OQ-002                 Number of NAND devices Confirm from intended
                         and chip-select        BOM/schematic; capacity
                         topology               calculations in current
                                                report are per 8-Gbit
                                                device.

  OQ-003                 Exact NAND fitted      Read device ID/parameter
                         revision and runtime   page on hardware;
                         geometry               validate
                                                one-program-per-page,
                                                ECC, bad-block markers,
                                                and timings.

  OQ-004                 NAND driver support in Inspect NCS v3.2.2 /
                         installed SDK          Zephyr 4.2.99 source;
                                                use compatible in-tree
                                                support only if
                                                verified, otherwise
                                                project-local SPI
                                                driver.

  OQ-005                 One-page-equivalent    Measure page
                         data-loss target       program/readback latency
                                                and test 3,924-byte
                                                transaction + 72-byte
                                                staging guard under
                                                abrupt power loss and
                                                storage faults.

  OQ-006                 30-day retention       Not a V1 hard limit;
                         capacity objective      retain as future capacity
                                                objective. Measure usable
                                                capacity and report actual
                                                estimates; no guarantee.

  OQ-007                 ADS1293                Verify one-lead
                         channel/electrode      configuration first;
                         configuration          document channel
                                                ordering and determine
                                                whether three-lead
                                                operation is
                                                technically/clinically
                                                valid.

  OQ-008                 USB hardware path      Verify nRF52840 native
                                                USB Full Speed routing
                                                and connector on the
                                                actual board; measure
                                                custom-protocol
                                                throughput.

  OQ-009                 Battery/power profile  Compare CR2450/CR2477 as
                                                applicable; measure
                                                voltage sag, peak
                                                current, runtime, and
                                                safe-stop margin.
  ----------------------------------------------------------------------

## P1 --- Needed before detailed integration/release testing

  -----------------------------------------------------------------------
  ID                     Open item                Required action
  ---------------------- ------------------------ -----------------------
  OQ-010                 Compression algorithm    Benchmark delta+Rice
                                                  lossless coding,
                                                  worst-case output size,
                                                  CPU/RAM, and exact
                                                  sample reconstruction.
                                                  Raw fallback is
                                                  mandatory.

  OQ-011                 Exact record binary      Validate candidate
                         layout                   84-byte
                                                  header/3,996-byte
                                                  payload area/16-byte
                                                  trailer and CRC
                                                  coverage with test
                                                  vectors and power-loss
                                                  tests.

  OQ-012                 Metadata pool sizing     Size journal,
                                                  manifests, events,
                                                  bad-block records, and
                                                  compaction reserve from
                                                  measured workload.

  OQ-013                 BLE GATT/framing         Finalize
                                                  characteristics,
                                                  payload schema, version
                                                  negotiation,
                                                  MTU/throughput, errors,
                                                  and command
                                                  idempotency.

  OQ-014                 USB protocol             Validate draft framing/chunking/resume in `HALTER_USB_Interface_Control_Document_v0.1.md`; authentication crypto and OS binding remain open.

  OQ-015                 Service authorization    Define credential
                         and production           provisioning, roles,
                         credentials              key
                                                  rotation/revocation,
                                                  offline behavior, and
                                                  audit records.

  OQ-016                 Prescription signing and Define production
                         firmware update policy   cryptographic formats,
                                                  key custody, secure
                                                  version persistence,
                                                  bootloader layout, and
                                                  recovery.

  OQ-017                 RTC/remaining-duration   Test time correction,
                         state machine            reset, expiry,
                                                  revocation, and
                                                  explicit resume after
                                                  RTC-invalid fault.

  OQ-018                 Lead-off and             Characterize
                         reconnection thresholds  AFE/electrode topology
                                                  and define stable
                                                  recovery interval.

  OQ-019                 Numeric performance      Finalize sampling
                         limits                   jitter, BLE throughput,
                                                  storage throughput,
                                                  queue limits, battery
                                                  runtime, and capacity
                                                  thresholds after
                                                  measurement.
  -----------------------------------------------------------------------

## P2 --- Product/production decisions

-   Future capacity work: determine whether lossless compression can materially improve retention after measured benchmarking; 30-day retention is not a V1 hard requirement.
-   Define and approve the production security design before enabling protected production operations; this requires a security owner/product authorization rather than an engineering guess.
-   Whether the pre-erased block reserve and resulting safe-stop behavior meet the intended recording-duration expectations.
-   Production-market/regulatory pathway, risk management, clinical
    validation, and quality-system obligations.
-   At-rest encryption and key recovery for production patient data.
-   Long-term archive compatibility and migration policy.
-   Validated phone/laptop compatibility matrix.

## Current known constraints

-   Local NAND recording is authoritative; no overwrite of unexported
    recordings.
-   Stored export only while acquisition is stopped.
-   Reclamation requires verified export plus authorization/audit.
-   RTC invalidity stops acquisition and requires authorized time
    restoration plus explicit resume.
-   BLE reconnect never resumes a stopped recording.
-   Storage-full, reset, and charging auto-resume only under the
    cause-dependent gates in the Architecture Decision Register.
-   One-device capacity calculations are not a proof of retention; exact
    NAND count must be confirmed.


## Current implementation gate (2026-10-19)

**No additional product decision is currently required to begin portable host-side implementation.** Proceed with repository/toolchain audit, storage serialization/CRC tests, NAND simulator/recovery model, and BLE/USB wire golden vectors. Do not guess the exact board target, pin assignments, NAND count, or production cryptography.

The following are evidence gates, not requests to make arbitrary design choices:

- OQ-001 through OQ-004 and OQ-008: hardware/SDK source audit before board-specific integration.
- OQ-005, OQ-011, OQ-012, OQ-019: timing, format, capacity, and power-failure evidence before performance claims.
- OQ-010: lossless compression remains deferred future work; no assumed compression ratio.
- OQ-014 through OQ-016: production security design and OS/device integration must be approved/tested before protected production workflows are enabled.
