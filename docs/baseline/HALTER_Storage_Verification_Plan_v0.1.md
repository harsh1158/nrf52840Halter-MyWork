# HALTER Storage Verification Plan

**Document ID:** HALTER-SVP-001\
**Version:** 0.1\
**Status:** Draft test plan\
**Related:** HALTER Storage Format Specification v0.2

## 1. Test strategy

Build a deterministic NAND model first, then run driver and integration
tests on the target nRF52840 board. The model must enforce one program
per page, block-level erase, bad-block behavior, ECC outcomes,
program/erase failures, and power loss at each storage operation
boundary.

Use Zephyr ztest/native simulation where practical for portable logic.
Hardware tests are required for actual command timing, ECC status,
program/erase behavior, acquisition timing, and power interruption.

## 2. Binary-format unit tests

-   Serialize/deserialize every header field using explicit byte offsets
    and little-endian encoding.
-   Verify the exact 4,096-byte page layout and CRC coverage (4,092
    bytes excluding the CRC field).
-   Test standard CRC-32/IEEE vectors.
-   Reject bad magic, unsupported format version, invalid field sizes,
    payload length \> 3,924, invalid commit signature, sequence-echo
    mismatch, CRC mismatch, invalid lead mode, and impossible sample
    counts.
-   Verify 24-bit signed sample encoding for minimum, maximum, zero, and
    representative negative values.
-   Verify sample count and raw payload alignment for one- and
    three-channel records.
-   Verify stable transaction IDs and sequence ordering across retries
    and recovery.

## 3. NAND model and driver tests

-   Read JEDEC/device ID and supported parameter page; compare expected
    geometry.
-   Reset and status-register behavior.
-   Page read and ECC status capture.
-   One-time page programming; a second program attempt to the same
    physical page must be rejected by the storage allocator and test
    model.
-   Program failure and erase failure status handling.
-   Block erase and post-erase verification.
-   Factory bad-block scan before any program/erase operation.
-   Runtime bad-block growth and capacity recalculation.
-   Timeout and recovery behavior without assuming an in-progress
    operation was cancelled.

## 4. Storage-engine tests

-   Append valid records and recover after clean shutdown.
-   Recover a valid page programmed just before reset but not
    acknowledged by firmware.
-   Reject partially programmed/CRC-invalid records.
-   Deduplicate identical physical copies with the same transaction ID
    and CRC.
-   Treat conflicting contents with the same transaction ID as a
    critical integrity fault.
-   Rebuild indexes/manifests from independently valid pages if journal
    state is damaged.
-   Rotate metadata journal without erasing the only valid state.
-   Compact mixed-content blocks; verify retained data and metadata
    before erasing source blocks.
-   Reject reclamation until export verification, authorization,
    retention, and audit checks pass.

## 5. Power-loss fault injection

Inject reset/power loss at each point:

1.  While the page is being filled in RAM.
2.  During SPI program-load transfer.
3.  During NAND program-execute busy time.
4.  After program completion but before status check.
5.  During read-back verification.
6.  After a valid page is stored but before firmware acknowledgement.
7.  During metadata record write/checkpoint rotation.
8.  During manifest finalization.
9.  During block compaction and metadata relocation.
10. During erase and post-erase verification.
11. During transfer verification and reclamation-state update.

Acceptance: no invalid record is accepted as complete; no retained block
is erased; valid committed data remains recoverable; gaps are explicitly
represented; no automatic resume bypasses authorization, clock, storage,
or health checks.

## 6. One-page-equivalent loss-budget tests

-   Confirm transaction raw-equivalent payload is capped at 3,924 bytes.
-   Confirm unique next-sample staging is capped at 72 bytes.
-   Include any additional buffer holding unique uncommitted samples in
    the same budget; no unaccounted queue is allowed.
-   At 2,250 bytes/s, 72 bytes equal 32 ms. Measure the complete
    page-program plus verification path at the selected SPI clock under
    BLE concurrency.
-   Inject slow operations, timeouts, and repeated failures. Firmware
    must stop acquisition before staging occupancy exceeds its validated
    hard limit.
-   Remove power during every operation phase and verify lost
    uncommitted ECG data does not exceed 3,996 raw-equivalent bytes.

This is a requirement to demonstrate on hardware, not a guarantee
inferred from the design alone.

## 7. Performance and soak tests

-   Measure sustained storage throughput with raw and candidate
    compressed encoding.
-   Measure worst-case page program, read-back, erase, metadata
    rotation, and compaction latency.
-   Verify acquisition at 250 samples/second/channel with BLE
    disconnected and connected.
-   Run continuous soak tests in one-lead mode; run three-lead tests
    only after AFE/electrode configuration is validated.
-   Track sequence gaps, buffer occupancy, storage queue backlog, ECC
    corrections, bad-block growth, and reset recovery.
-   Demonstrate storage throughput greater than the maximum configured
    input rate with a documented margin.

## 8. Future lossless-compression evaluation (not a V1 implementation gate)

-   `RAW24` is the initial mandatory encoding.
-   Benchmark delta plus Rice coding independently per page/channel.
-   Decompress and compare every ADC sample exactly with the original
    input.
-   Test noisy/high-entropy data, abrupt changes, minimum/maximum
    values, and random test vectors.
-   If encoded output exceeds 3,924 bytes, use raw encoding.
-   Record compression ratio distribution, worst-case size, CPU cycles,
    RAM, and retention estimate. Do not claim 30-day retention from
    average ratio alone.

## 9. Release evidence

Every run records firmware commit/build ID, SDK version, board/hardware
revision, NAND identity, test configuration, raw measurements,
pass/fail, logs, and issue IDs. Failures must be reproducible, fixed,
and retested. No critical failure may be waived solely because a
normal-path demo works.


### Compression acceptance criteria for a future implementation

- Exact sample-for-sample reconstruction to signed RAW24 for every accepted test vector.
- Codec identifier/version and encoded/uncompressed lengths are explicit in the record and archive manifest.
- Worst-case encoded output is bounded; RAW24 fallback is always available.
- No unbounded cross-transaction codec state; corruption in one transaction must not make later transactions undecodable.
- Benchmark representative clean ECG, high-noise/artifact data, all supported lead modes, and adversarial input patterns.
- Record ratio distribution (including worst case), CPU cycles, peak RAM, energy, encode/decode latency, flash write impact, and fault-recovery results.
- Verify older RAW24 records remain readable and unknown codecs fail closed with a clear diagnostic.
