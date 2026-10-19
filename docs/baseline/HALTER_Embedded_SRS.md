# HALTER Embedded Firmware Software Requirements Specification

> **Revision note v0.2:** Updated to the current architecture decisions
> as of 2026-10-19. Where this document conflicts with the Architecture
> Decision Register or Storage Format Specification, the newer approved
> architecture baseline governs; unresolved items remain open rather
> than assumed complete.

**Document ID:** HALTER-EMB-SRS\
**Version:** 0.1\
**Status:** Draft baseline --- architecture and hardware feasibility
review required\
**Target:** nRF52840, nRF Connect SDK v3.2.2 / Zephyr 4.2.99 (selected
baseline; exact board target to be confirmed)\
**Related:** HALTER Product Requirements, Android SRS, Interface
Contracts

## 1. Purpose and scope

This SRS defines embedded firmware behavior for the HALTER engineering
prototype and the intended product direction. Confirmed requirements are
separated from unresolved implementation choices. It does not assert
clinical validation or production readiness.

## 2. Platform and interfaces

-   MCU: Nordic nRF52840.
-   RTOS/SDK: Zephyr via nRF Connect SDK.
-   ECG AFE: TI ADS1293.
-   Accelerometer: LIS3DHTR.
-   Storage: Alliance AS5F38G04SND-08LIN serial NAND, nominal 8 Gbit.
-   RTC: external RTC with backup supply.
-   Indicators: RGB LED.
-   Radio: BLE.
-   USB: nRF52840 native USB Full Speed selected for a custom
    service-export protocol; verify that the chosen board/PCB routes USB
    D+/D− and supports the required connector/power arrangement.

All peripheral pin assignments, bus speeds, interrupt routes, DMA/buffer
behavior and board-specific constraints require schematic/board review.

## 3. Functional requirements

### 3.1 Startup and self-test

-   **EMB-BOOT-001:** On boot, initialize and validate critical
    subsystems before permitting recording.
-   **EMB-BOOT-002:** Validate RTC state/time plausibility, NAND
    availability/recovery, AFE communication, device health, and
    relevant security/configuration state.
-   **EMB-BOOT-003:** Report recoverable versus critical faults
    distinctly.
-   **EMB-BOOT-004:** If critical validation fails, block recording and
    preserve stored data.
-   **EMB-BOOT-005:** After reset or power loss, recover valid records
    and identify interrupted intervals. Automatically resume only if the
    same assignment remains valid and all recovery checks pass;
    expiry/revocation, invalid RTC, unresolved duration, incomplete
    storage recovery, or critical faults block automatic resume.

### 3.2 ECG acquisition

-   **EMB-ECG-001:** Target acquisition rate is 250
    samples/second/channel.
-   **EMB-ECG-002:** Preserve raw ADC sample values in the canonical
    stored record.
-   **EMB-ECG-003:** Support one-lead acquisition as the first
    demonstration target.
-   **EMB-ECG-004:** Assess three-lead feasibility only after verifying
    AFE configuration, electrode topology and derivation requirements.
-   **EMB-ECG-005:** Detect and record acquisition overruns, sequence
    discontinuities and missing intervals.
-   **EMB-ECG-006:** Continue after a recoverable acquisition gap only
    if local data integrity remains safe; otherwise stop safely and log
    the fault.
-   **EMB-ECG-007:** Do not fabricate or silently interpolate missing
    samples in stored source data.
-   **EMB-ECG-008:** Characterize sample clock stability and timing
    drift; sequence counters alone do not prove wall-clock accuracy.

### 3.3 Lead/contact validation

-   **EMB-LEAD-001:** Validate patch identity and supported
    electrode/contact conditions before start and resume.
-   **EMB-LEAD-002:** Block start/resume when required validation fails.
-   **EMB-LEAD-003:** During recording, flag contact-loss intervals and
    continue acquisition where technically possible.
-   **EMB-LEAD-004:** Record recovery only after contact remains valid
    for a hardware-tested stability interval.
-   **EMB-LEAD-005:** Expose per-electrode status only where the actual
    AFE/electrode topology reliably supports it.
-   **EMB-LEAD-006:** Distinguish contact problems from AFE
    communication faults and critical hardware faults.
-   **OPEN:** Patch-ID circuit, exact contact thresholds,
    debounce/stability durations, fault codes and supported electrode
    topology.

### 3.4 Recording state machine

Required conceptual states include: boot/self-test, idle/ready,
recording, paused/waiting-for-resume, stopped/finalized, expired,
storage-full, RTC-invalid, critical fault, updating/recovery. Exact enum
names are architecture decisions.

-   **EMB-REC-001:** Accept start only from an allowed state and after
    operator authorization and all prerequisites pass.
-   **EMB-REC-002:** Persist accepted prescription and recording/session
    state transactionally.
-   **EMB-REC-003:** Prescription duration starts at accepted recording
    start, not provisioning time.
-   **EMB-REC-004:** Reject starts after explicit start-by deadline; no
    grace period.
-   **EMB-REC-005:** Enforce expiry using validated battery-backed RTC
    and UTC/epoch semantics.
-   **EMB-REC-006:** If RTC validity fails during active recording, stop
    acquisition immediately and record the fault/interruption where
    possible.
-   **EMB-REC-007:** Do not resume after RTC failure until time is
    restored/validated, prescription is rechecked, hardware checks pass
    and an authorized operator explicitly resumes.
-   **EMB-REC-008:** Default BLE disconnection behavior is to continue
    local recording when all other conditions remain valid.
-   **EMB-REC-009:** BLE reconnection alone must not resume a
    paused/stopped session.
-   **EMB-REC-010:** Pause finalizes the current segment but keeps the
    overall session resumable if still valid.
-   **EMB-REC-011:** Resume creates a new segment within the same
    session.
-   **EMB-REC-012:** Manual stop finalizes the session permanently; the
    stopped session cannot be resumed.
-   **EMB-REC-013:** Invalid state transitions return a state-specific
    error without changing state.
-   **EMB-REC-014:** Expiry, invalid RTC, critical battery, storage full
    and critical data-integrity/hardware faults override optional
    behavior.
-   **EMB-REC-015:** Authorized pause/resume requests require a reason
    code; optional note may be included.
-   **EMB-REC-016:** Audit start/stop/pause/resume, expiry, interruption
    and relevant authorization outcomes.

### 3.5 Time and prescription

-   **EMB-TIME-001:** Use 64-bit Unix epoch seconds with UTC semantics
    as the canonical timestamp representation.
-   **EMB-TIME-002:** Use block timestamp anchors and sample sequence
    counters to represent nominal sample continuity.
-   **EMB-TIME-003:** Validate RTC status, plausible date/time and
    continuity indicators.
-   **EMB-TIME-004:** Only an authorized, authenticated, validated
    operation may correct device time.
-   **EMB-TIME-005:** Preserve historical timestamps; represent clock
    corrections as separate audit events.
-   **EMB-TIME-006:** Forward correction triggers immediate expiry
    revalidation; an expired prescription remains stopped and requires
    reauthorization.
-   **EMB-TIME-007:** Backward correction requires revalidation and
    audit; it must not silently extend an expired prescription.
-   **EMB-TIME-008:** A prescription includes start-by timestamp and
    duration; extensions must be authorized and durably committed before
    the existing deadline.
-   **EMB-TIME-009:** Prescription payloads for intended product are
    digitally signed and verified offline.
-   **OPEN:** Prescription encoding, signature algorithm, device
    binding, key rotation/revocation details, accepted time tolerance
    and exact audit record layout.

### 3.6 NAND storage and recovery

-   **EMB-STOR-001:** Implement sequential append-only recording.
-   **EMB-STOR-002:** Store raw samples and metadata including session
    identity, pseudonymous patient ID, lead configuration, sample rate,
    timestamp anchors, sequence counters, segment boundaries and
    contact-quality events.
-   **EMB-STOR-003:** Use a self-validating single-program page record
    with embedded commit signature and CRC-32/IEEE; accept a page only
    after all format, sequence, CRC, and NAND ECC validity rules pass.
    Never program a page a second time.
-   **EMB-STOR-004:** On reset, scan/recover valid committed records and
    identify incomplete records.
-   **EMB-STOR-005:** Never overwrite unexported/unarchived sessions.
-   **EMB-STOR-006:** When storage is full, stop safely and report the
    condition.
-   **EMB-STOR-007:** Account for NAND bad blocks, ECC and wear
    management using verified device and Zephyr driver capabilities.
-   **EMB-STOR-008:** Keep audit events recoverable and avoid silently
    deleting device/cross-session audit history when ECG data is
    reclaimed.
-   **EMB-STOR-009:** Reclamation eligibility applies only to a specific
    fully exported and verified session after explicit authorized
    confirmation.
-   **EMB-STOR-010:** Make reclamation state recoverable after reset.
-   **OPEN/VALIDATION:** Candidate 4,096-byte page layout and
    one-page-equivalent loss budget are documented in
    HALTER_Storage_Format_Spec_v0.4.md. Driver commands, field
    serialization, reserve sizes, compression, and power-loss behavior
    still require hardware validation.

### 3.7 Data continuity and faults

-   **EMB-DATA-001:** Use sequence counters and explicit gap/segment
    events to detect missing, duplicate or out-of-order samples.
-   **EMB-DATA-002:** Distinguish acquisition gaps from BLE streaming
    gaps.
-   **EMB-DATA-003:** Do not fill gaps silently or mark reconstructed
    values as original samples.
-   **EMB-DATA-004:** If NAND/overrun faults threaten local data
    integrity, stop safely and preserve the last valid committed record.
-   **EMB-DATA-005:** Record reset, RTC fault, contact loss/recovery,
    low battery, NAND fault and other relevant interruption events where
    possible.
-   **EMB-DATA-006:** Define measurable acceptance thresholds after
    hardware characterization.

### 3.8 BLE and command security

-   **EMB-BLE-001:** Provide live ECG streaming plus device status for
    active supported configuration.
-   **EMB-BLE-002:** If BLE bandwidth is insufficient, preserve local
    recording and report live-stream gaps.
-   **EMB-BLE-003:** Stored-recording transfer occurs only while
    acquisition is stopped.
-   **EMB-BLE-004:** Support one active stored-recording transfer per
    device.
-   **EMB-BLE-005:** Resume interrupted transfer from last verified
    chunk after validating transfer identity and received data.
-   **EMB-BLE-006:** Use authenticated encrypted BLE for intended
    product.
-   **EMB-BLE-007:** Use authenticated messages and anti-replay sequence
    numbers for privileged commands.
-   **EMB-BLE-008:** Reject stale/repeated commands; return the prior
    result for duplicate commands without executing the operation twice.
-   **EMB-BLE-009:** Require application-level authorization in addition
    to BLE bond.
-   **EMB-BLE-010:** Enforce operator permissions in firmware/device
    protocol, not only in the Android UI.
-   **EMB-BLE-011:** Audit unauthorized/malformed privileged commands
    and security-relevant failures where feasible.
-   **OPEN:** GATT service/characteristics, framing, MTU, notification
    rate, payload encoding, error codes, session keys, authentication
    message format and durable idempotency design.

### 3.9 LED and status

-   **EMB-LED-001:** Provide documented blink patterns for major
    statuses/faults.
-   **EMB-LED-002:** Do not rely on color alone.
-   **EMB-LED-003:** Display the highest-priority active condition while
    logging simultaneous conditions.
-   **EMB-LED-004:** Provide a recognizable periodic recording pulse.
-   **EMB-LED-005:** Latch critical fault indication until cleared
    through recovery.
-   **OPEN:** Exact colors, timings, priority ordering, low-battery
    thresholds and recovery clearing rules.

### 3.10 Firmware update and debug

-   **EMB-OTA-001:** Intended product verifies cryptographically signed
    firmware and enforces approved version/anti-rollback policy.
-   **EMB-OTA-002:** Updates are prohibited during active recording and
    require safe session finalization first.
-   **EMB-OTA-003:** Verify package signature, compatibility, package
    integrity and version policy before installation.
-   **EMB-OTA-004:** Require explicit authorized confirmation before
    each update.
-   **EMB-OTA-005:** Interrupted updates recover a known-good image or
    controlled recovery mode while preserving ECG NAND data.
-   **EMB-OTA-006:** Preserve readability of supported existing storage
    formats; do not perform destructive migration during update.
-   **EMB-OTA-007:** Post-update validate firmware/version, RTC, NAND
    recovery/access, AFE communication and critical health.
-   **EMB-OTA-008:** Audit authorization, package checks,
    start/progress/result/failure/recovery/rollback/cancellation.
-   **EMB-OTA-009:** Separate engineering and production builds;
    production must not include silent engineering bypasses.
-   **EMB-OTA-010:** Restrict production debug access using supported
    hardware security mechanisms.
-   **OPEN:** Bootloader feasibility, internal flash capacity, staging
    capacity, dual-image feasibility, recovery path, signing process and
    root-key compromise recovery.

## 4. Security requirements

-   Separate trust roots for prescription signing, operator
    authorization, and firmware signing.
-   Unique device identity and per-device credentials; no product-wide
    shared secrets.
-   Controlled credential rotation/recovery and audit.
-   QR setup credential is not a long-term private key and is not
    operator authorization.
-   Engineering build uses non-identifying test data only.
-   Production lock-down requires authorized manufacturing/service
    procedure and verification of configuration.
-   CRC is not cryptographic authentication or confidentiality.
-   Intended-product archive encryption, authenticated encrypted BLE,
    and secure key provisioning require implementation before production
    use.

## 5. Verification strategy

Verification methods include unit tests, hardware-in-loop/bench tests as
feasible, simulated ECG, fault injection, power interruption tests, NAND
recovery tests, BLE throughput/reconnect tests, security negative tests,
and regression tests. HIL is not assumed to be a V1 requirement; testing
equipment and fixtures must be defined.

Quantitative limits are to be established after hardware
characterization. Every failed test must be recorded, corrected, and
retested. The final mandatory-test acceptance gate remains open.
