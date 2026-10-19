# HALTER Firmware Architecture

**Version:** 0.2\
**Status:** Working implementation baseline

## 1. Principles

-   Acquisition timing is independent of BLE, USB, NAND, and cloud
    connectivity.
-   One storage worker owns all NAND mutations and metadata operations.
-   Local NAND data is authoritative until verified export and
    authorized reclamation.
-   Every stored page is independently verifiable and programmed once.
-   Never fabricate samples, silently hide gaps, or present incomplete
    data as complete.
-   Device firmware enforces authorization and lifecycle rules; app UI
    is not a security boundary.
-   Hardware-dependent claims require bench evidence.

## 2. Logical modules

-   `app/`: startup orchestration and main state machine.
-   `modules/acquisition/`: ADS1293 setup, data-ready servicing, sample
    decoding, sequence/timing anchors, lead/contact state.
-   `drivers/halter_nand/`: project-local Alliance SPI NAND low-level
    driver.
-   `modules/storage/`: page serializer, CRC, single-page loss budget,
    allocation, append log, metadata journal, manifests, recovery,
    compaction, reclamation.
-   `modules/time_service/`: RTC validity, UTC anchors, monotonic time
    mapping, authorized corrections.
-   `modules/recording/`: prescription/assignment lifecycle,
    session/segment identities, allowed transitions, automatic-resume
    gates.
-   `modules/health/`: POST, runtime health, severity, bounded recovery.
-   `modules/event_log/`: structured persistent event records and
    retention.
-   `modules/security/`: pairing, service authorization, prescription
    verification, anti-replay, firmware trust policy.
-   `modules/ble_service/`: live ECG, status, events, command/response
    framing, capability negotiation.
-   `modules/usb_service/`: custom USB service protocol, only when
    acquisition is stopped.
-   `modules/transfer/`: resumable export, chunk verification, transfer
    state, reclamation eligibility.
-   `tests/`: native tests, NAND simulator, ztest, fault injection,
    hardware test utilities.

Names are suggested source-tree organization; Claude must inspect the
existing repository before creating or moving files.

## 3. Data path

1.  ADS1293 data-ready signal triggers time-critical sample servicing.
2.  Acquisition records samples and sequence/timing information without
    blocking on storage.
3.  The current transaction holds at most 3,924 raw-equivalent bytes.
4.  When the transaction is handed to the storage worker, acquisition
    may stage at most 72 additional raw-equivalent bytes.
5.  The storage worker builds/programs one 4,096-byte self-validating
    record page, checks program status, reads back, validates ECC and
    CRC, then acknowledges the transaction.
6.  If the operation threatens the 72-byte staging limit, acquisition
    stops safely before the one-page-equivalent loss budget is exceeded.
7.  BLE live streaming receives an independent copy/queue; BLE
    congestion never compromises local recording.

No other queue may hold unaccounted unique uncommitted ECG samples. All
additional buffers must be included in the 3,996-byte raw-equivalent
loss budget.

## 4. Storage worker and driver ownership

The low-level driver exposes bounded reset/identify/status, page-read,
one-time page-program, block-erase, ECC-status, and bad-block
operations. The storage engine owns physical allocation and transaction
identity. Other modules must not access NAND directly.

The driver must not silently retry a program into the same physical
page. A timed-out operation is not assumed cancelled. Ambiguous pages
are read/validated if safe; retries use a new physical page while
preserving logical transaction identity.

## 5. Scheduling

-   Highest priority: data-ready/sample servicing and timing-critical
    acquisition work.
-   Storage worker: sufficiently high priority to complete bounded
    operations and stay within the staging window; must never block the
    acquisition path.
-   BLE control/status: responsive but lower than timing-critical
    acquisition.
-   Nonessential diagnostics, compaction planning, and background
    maintenance: defer under pressure.

Exact Zephyr priorities, ISR behavior, work queues, and SPI transfer
mode must be validated on target hardware. Interrupt handlers must
remain short and must not perform blocking NAND operations or heavy
compression.

## 6. Recording state machine

Conceptual states: boot/self-test, unconfigured, ready, recording,
interrupted/recovering, paused, storage-full, low-battery/charging,
RTC-invalid, expired/revoked, restricted fault, sync/export, firmware
update/recovery, finalized.

Automatic resume is cause-dependent:

-   Reset/power interruption: recover and resume the same assignment
    only if RTC, remaining duration, storage, battery, AFE,
    leads/contact, and health checks pass and no expiry/revocation
    occurred.
-   Charging/replacement: same valid assignment may resume automatically
    after checks.
-   Storage full: after verified authorized reclamation, same valid
    assignment may resume automatically after checks.
-   RTC invalid: authorized service restores/validates time;
    prescription and remaining duration are rechecked; explicit
    authorized resume is required.
-   Expiry/revocation, manual stop, unresolved remaining duration,
    incomplete storage recovery, or critical fault: no automatic resume.
-   Manual pause requires authorized resume and creates a new segment.
-   BLE disconnect does not stop otherwise-safe local recording; BLE
    reconnect does not resume a stopped recording.

The complete transition table must include state entry conditions,
persistent updates, event IDs, notification behavior, and forbidden
transitions.

## 7. BLE and USB

BLE has separate logical message types for live ECG, status,
events/alarms, and control commands. Live streaming starts from the
current acquisition point after reconnect, not by replaying old samples
as live data. Protocol version/capability negotiation and device-side
authorization are required.

USB uses a custom vendor-specific service protocol on nRF52840 native
USB Full Speed, subject to board routing. Stored export is allowed only
when acquisition is stopped. Transfer is resumable by stable transaction
ID and verified chunk; read/copy/upload alone never authorizes
reclamation.

## 8. Time and sample identity

Use 64-bit sample sequence counters and explicit UTC/monotonic anchors.
UTC is wall-clock metadata; monotonic time and sequence order define
sample continuity. Never rewrite historical timestamps silently after
correction. Invalid RTC blocks acquisition until authorized correction
and explicit resume.

## 9. Security

-   Authenticated encrypted BLE for intended product.
-   Device-side role authorization for privileged service actions.
-   Signed prescription and firmware verification in production
    architecture.
-   Anti-replay command sequence/idempotency rules.
-   Production release signing separated from engineering/demo keys.
-   No automatic resume after expiry/revocation or critical security
    fault.
-   NAND at-rest encryption is deferred for the earliest demo; this
    deferral must not be misrepresented as production security
    completion.

## 10. Implementation constraints

-   Keep NCS v3.2.2 / Zephyr 4.2.99 unless a documented decision changes
    it.
-   Start with host-side serializer, CRC, NAND simulator, and tests
    before hardware integration.
-   Do not invent the exact board target, pin map, NAND count, or
    clinical acceptance thresholds.
-   Keep requirements, decision register, and interface contracts
    updated with implementation changes.


## Storage encoding extensibility (A218)

V1 stores canonical signed RAW24 samples. The storage service owns codec dispatch; acquisition, BLE streaming, session lifecycle, and USB transport must not depend on a particular NAND codec. Persist an explicit encoding ID/version and lengths in each transaction and expose the encoding through archive metadata. Keep the RAW24 path as the mandatory fallback. Future lossless compression is evaluated offline first and is not enabled until exact reconstruction, worst-case output, resource budget, fault recovery, and host compatibility are proven. Thirty-day retention is not a V1 hard limit.
