# HALTER Implementation Plan --- Claude-ready

**Version:** 0.3\
**Status:** Initial implementation sequence

## Guiding approach

Implement portable logic and automated tests first, then bring up the
actual NAND and ADS1293 hardware. Do not attempt a full application
rewrite in one pass. Each milestone must build/test, update docs, and
report known gaps.

## Milestone 0 --- Repository and board audit

-   Inspect the existing repository and preserve existing
    structure/conventions.
-   Record NCS/Zephyr/toolchain versions and actual build commands.
-   Identify the exact board target and schematic/pin map; do not guess
    them.
-   Inspect the installed Zephyr tree for `jedec,spi-nand` support and
    determine whether a project-local driver is needed.
-   Confirm the number of NAND devices and chip-select arrangement from
    the BOM/schematic.
-   Produce a short audit report before hardware-specific code.

## Milestone 1 --- Portable storage record library

-   Implement explicit serialization/deserialization for the candidate
    4,096-byte page.
-   Implement CRC-32/IEEE and standard test vectors.
-   Validate payload bounds, commit signature, transaction-sequence
    echo, sample count, version, lead mode, and timing fields.
-   Implement RAW24 encode/decode tests for one and three channels.
-   Use RAW24 as the V1 canonical storage encoding. Keep the codec field/versioning and RAW24 fallback path explicit so future lossless compression can be added without changing BLE/USB framing. Compression benchmarking is deferred future work, not a V1 release gate.
-   Add unit tests for malformed, truncated, corrupt, duplicate, and
    unsupported records.

**Exit criteria:** All record-format tests pass on host/native
simulation; no hardware dependencies.

## Milestone 2 --- NAND simulator and recovery engine

-   Build a model enforcing one program per page and block-level erase.
-   Model factory/runtime bad blocks, ECC outcomes, P_FAIL/E_FAIL,
    timeouts, and power interruption.
-   Implement append-only allocation, stable transaction IDs, recovery
    scan, duplicate handling, metadata journal, and manifest
    reconstruction.
-   Inject power loss at each operation boundary.

**Exit criteria:** No invalid record accepted; no retained data erased;
recovery tests pass; one-page-equivalent loss budget enforced in the
model.

## Milestone 3 --- Physical NAND driver

-   Implement project-local driver with Zephyr SPI API, unless source
    audit establishes compatible in-tree support.
-   Support reset, ID/parameter page, status, page read, one-time page
    program, block erase, ECC status, factory bad-block scan, and
    bounded waits.
-   Start with a conservative SPI clock (8 MHz) until the selected
    peripheral/board is verified.
-   Never issue a second program to a page.

**Exit criteria:** Driver passes bench tests for ID,
read/program/verify/erase, ECC, bad blocks, and timing.

## Milestone 4 --- Storage worker and acquisition buffer

-   Integrate single-writer storage worker.
-   Implement 3,924-byte transaction cap and 72-byte staging guard.
-   Stop acquisition before staging exceeds its validated hard limit.
-   Ensure no unaccounted queue contains unique uncommitted samples.
-   Integrate ADS1293 data-ready and 250 SPS sampling after board/pin
    validation.

**Exit criteria:** Sustained operation with BLE active; no unexplained
sequence gaps; operation timing stays within validated staging window;
fault injection demonstrates loss budget.

## Milestone 5 --- Metadata, manifests, and lifecycle

-   Implement event log, metadata journal rotation, segment manifest,
    assignment summary, capacity estimation, bad-block health, and safe
    reclamation.
-   Implement cause-dependent automatic-resume state machine.
-   Keep RTC invalidity, expiry/revocation, manual stop, critical
    faults, and incomplete recovery as hard blocks.

**Exit criteria:** State transition tests, reset recovery, capacity-full
behavior, and reclamation authorization tests pass.

## Milestone 6 --- BLE and USB integration

-   Implement versioned GATT contract using `HALTER_BLE_Wire_Schema_v0.1.json`, live ECG/status/events, capability negotiation, and safe reconnect behavior.
-   Implement the draft custom USB protocol in `HALTER_USB_Interface_Control_Document_v0.1.md` only after board routing is verified.
-   Support resumable transfer by stable archive/transfer identity, 4,096-byte chunks, per-chunk verification, and final archive digest verification.
-   USB stored export requires acquisition stopped.

**Exit criteria:** Firmware/app contract tests and interrupted-transfer
tests pass; throughput measured.

## Milestone 7 --- Security and release verification

-   Implement test/demo credentials separately from production key
    flows.
-   Add device-side authorization, command anti-replay/idempotency,
    prescription verification, firmware signing/anti-rollback design,
    and security negative tests according to the approved scope.
-   Run performance, power, actual-capacity/retention-estimation, and fault-injection tests. Do not treat 30-day retention as a V1 pass/fail gate.

**Exit criteria:** Critical gates pass or are explicitly tracked as
unresolved risks. No hardware behavior is claimed without test evidence.

## Reporting format for each Claude milestone

1.  Files inspected/changed.
2.  Architecture decisions applied.
3.  Build commands and exact results.
4.  Unit/integration tests and results.
5.  Hardware tests not performed (state explicitly).
6.  Open blockers and next milestone.


## Cross-cutting contract gate (before subsystem integration)

- Build host-side golden-vector tests for every wire/storage field layout before writing app/firmware integration code.
- Add malformed-length, unknown-version, reserved-bit, duplicate-request, stale-session, and reconnect tests.
- Keep BLE live sample encoding (`RAW24` V1) independent of the NAND codec. Keep USB framing independent of both the NAND page layout and future storage codec.
- Every public API must return explicit error/state outcomes; do not convert uncertain storage or authorization state into success.
- Track each test result as `PASS`, `FAIL`, or `NOT RUN`; never represent unexecuted hardware tests as passed.
