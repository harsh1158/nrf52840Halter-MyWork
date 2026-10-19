# HALTER Product Requirements Baseline

> **Revision note v0.2:** Updated to the current architecture decisions
> as of 2026-10-19. Where this document conflicts with the Architecture
> Decision Register or Storage Format Specification, the newer approved
> architecture baseline governs; unresolved items remain open rather
> than assumed complete.

**Document ID:** HALTER-PRD\
**Version:** 0.1\
**Status:** Requirements baseline --- engineering and architecture
review required\
**Scope:** Confirmed product decisions through Decision 91\
**Important:** This document consolidates the decisions recorded in the
HALTER requirements conversation. It is not a clinical, regulatory, or
production release authorization.

## 1. Purpose and product scope

HALTER is a battery-operated wearable ECG monitoring patch consisting of
a stickable electrode patch and a reusable core module. The long-term
intended direction is physician-prescribed medical monitoring. V1 is an
engineering feasibility prototype/client demonstration, not a clinically
validated or production-ready medical device.

The initial platform comprises: - Nordic nRF52840 MCU (selected
production target; exact Zephyr board target and pin map remain to be
confirmed) - TI ADS1293 ECG analog front end (AFE) - LIS3DHTR
accelerometer - Alliance AS5F38G04SND-08LIN nominal 8-Gbit serial NAND
(nominal 1 GB) - RGB LED - External RTC with backup supply - Candidate
CR2450 or CR2477 coin-cell battery; final selection remains open

Firmware uses nRF Connect SDK / Zephyr. Android is the only mobile
platform for the initial demo. The minimum supported Android version is
Android 12, with a defined list of validated phone models.

## 2. Confirmed V1 scope and boundaries

### 2.1 Included

-   250 samples/second/channel as the target acquisition rate.
-   One-lead acquisition first, followed by three-lead feasibility
    validation.
-   Local ECG recording to NAND.
-   Authorized start, pause, resume, stop, prescription expiry, and
    recovery workflows.
-   BLE live ECG/status streaming and authorized device control.
-   USB is the sole V1 path for bulk historical ECG export; BLE does not
    replay or download historical ECG records.
-   Verified stored-data export; USB export is a required product
    capability but may be a separately tracked dependency for the
    initial demo.
-   Android waveform, device status, QR setup/device identification,
    event history, alerts, archive verification, and controlled
    deletion.
-   Bench testing with simulated ECG and hardware tests.
-   Demo evidence including test results, relevant logs, known
    limitations, and outstanding issues.

### 2.2 Explicitly out of scope for V1

-   Clinical validation or claims of diagnostic performance.
-   Disease detection or automated diagnosis in the Android app.
-   A production-ready regulatory claim.
-   A guaranteed 30-day local ECG retention requirement for V1. Thirty
    days remains a future capacity target to evaluate, not a release
    guarantee.
-   Future 7-lead/12-lead support; these are future-product
    possibilities and require separate hardware/electrode validation.
-   Automatic cloud backup in V1.
-   NAND encryption for the earliest engineering demo; intended-product
    security requirements still apply after the demo.
-   USB export completion as a hard gate for the initial demo, if
    tracked transparently as a separate dependency.

## 3. Acquisition and waveform requirements

-   Target sampling rate: 250 samples/second/channel.
-   Preserve raw sample values in the stored source data.
-   Display one clearly labeled waveform per lead in the active,
    supported configuration.
-   Use documented time and amplitude scales with controlled zoom/scale
    settings.
-   Display an ECG-style grid with defined time and amplitude markings.
-   Any display processing must be documented and must not conceal
    missing or invalid data.
-   Mark affected intervals and show visible gaps for missing/invalid
    samples.
-   Distinguish BLE streaming gaps from acquisition gaps. A live-stream
    gap does not by itself establish that local NAND data is missing.
-   Validate actual electrode topology, ADS1293 configuration, and
    supported lead derivation before claiming three-lead support.
-   Do not represent poor-contact intervals as reliable ECG merely
    because samples exist.
-   V1 display is waveform/technical status only; no disease detection.

## 4. Recording lifecycle and authoritative rules

Firmware is authoritative for acquisition, recording state, prescription
enforcement, storage-full behavior, fault handling, and safety-related
transitions.

-   Recording begins only after an authorized operator command and
    successful validation of prescription, trusted time, patch identity,
    contact/electrode readiness, and device health.
-   Prescription duration begins at accepted recording start.
    Provisioning a prescription does not start its duration.
-   Prescription includes an explicit start-by timestamp and duration.
    Starting after the deadline is rejected and requires
    reauthorization. No grace period.
-   Prescription expiry is enforced using UTC/Unix epoch semantics and a
    battery-backed RTC.
-   RTC invalidity during active recording causes immediate acquisition
    stop. Start/resume is blocked until time is restored and validated,
    prescription is rechecked, device checks pass, and an authorized
    operator explicitly resumes.
-   Clock corrections must preserve historical timestamps and create
    separate audit events. They must not silently extend an expired
    prescription.
-   Default behavior on BLE disconnection is to continue local
    acquisition/recording if all other conditions remain valid.
    Reconnection alone never resumes a paused/stopped session.
-   One paired/authorized phone at a time.
-   Manual stop and pause/resume require the relevant operator
    permissions. Manual pause/resume requires a reason code; a short
    note is optional.
-   Pause ends the current segment while keeping the overall session
    resumable if all checks pass. Resume creates a new segment in the
    same session. Manual stop finalizes the session permanently.
-   Expiry, invalid RTC, critical battery, storage full, and critical
    hardware/data-integrity faults take precedence over optional app
    policies.
-   A contact-loss event should be logged and the affected interval
    flagged; acquisition may continue where technically possible.
    Start/resume is blocked until contact validation passes.
-   Planned battery removal requires a safe stop first. After unexpected
    reset/power interruption, recover valid records and mark interrupted
    intervals. Automatic resume is allowed only for the same still-valid
    assignment after all recovery checks pass; it is never allowed after
    expiry/revocation, invalid RTC, unresolved remaining duration, or
    critical faults.
-   No automatic restart solely because power or BLE connectivity
    returns.

## 5. Prescription, identity, and operator authorization

-   Prescriptions are provisioned through Android by authorized
    personnel.
-   Intended-product prescriptions are cryptographically signed and
    verified offline by firmware.
-   Prescription signing, operator authorization, and firmware signing
    use separate trust roots/keys.
-   Trust updates and revocations are authenticated and audited.
    Unknown/revoked signing keys cause rejection.
-   Operator accounts have unique identities; shared privileged accounts
    are not allowed.
-   Roles: Clinician/Prescriber, Monitoring Operator, Service
    Technician. Role names alone do not grant access; permissions must
    be explicitly assigned and verified.
-   Only Prescriber role may create/modify prescriptions. Signing
    authority is a separate controlled organization/service function.
-   Export/download permissions are distinct from data
    reclamation/deletion permissions.
-   Signed operator authorization records have configurable time-limited
    validity. Expired authorization blocks privileged actions requiring
    it; it does not itself interrupt an active recording.
-   Offline revocation cannot be known by a disconnected device until an
    authenticated update is received; this residual risk must be
    documented.
-   BLE LE Secure Connections with device-specific out-of-band setup is
    the intended initial pairing path, subject to feasibility
    validation.
-   QR/barcode scanning identifies the device/setup record; scanned
    identity must be matched against authenticated BLE device identity.
-   QR setup credential is for initial pairing/setup only, not a
    substitute for operator authorization. It must not expose long-term
    private keys and should be restricted after initial setup.
-   Replacing the authorized phone requires controlled recovery,
    revocation of the old phone authorization/bond, and stopping any
    active recording first.
-   Ordinary reset preserves valid security state and must not bypass
    expiry, restore revoked access, or reset prescription timing.
-   Reassignment is service-authorized and blocked until required
    recordings are exported and verified; historical audit must be
    preserved.
-   Privileged BLE commands require authenticated messages and
    anti-replay protection. Duplicate operations must not execute twice;
    durable operations require transaction handling.

## 6. Storage, archive, and data retention

-   Store raw ADC samples plus metadata in a sequential append-only NAND
    recording log.
-   NAND layer must address bad blocks, ECC and wear management as
    supported by the selected device/driver.
-   Records require commit boundaries so reset recovery can distinguish
    valid committed data from incomplete writes.
-   Never overwrite unarchived recordings.
-   Storage full causes a safe stop; no automatic overwrite.
-   Preserve session IDs, pseudonymous patient ID, lead configuration,
    sampling rate, timestamp anchors, sequence counters, segment/gap
    boundaries, and contact-quality events.
-   Canonical export is a versioned binary archive; a readable export
    such as CSV may be offered as an additional representation.
-   Integrity currently specified as CRC-based checks, with exact
    variant/coverage still open. CRC detects accidental corruption; it
    does not provide cryptographic authenticity or confidentiality.
-   Transfer should resume from the last verified chunk after transfer
    identity and received data are validated.
-   Incomplete downloads remain temporary/unverified and must not be
    presented as complete.
-   Device NAND data may be reclaimed only after the specific archive is
    completely exported, verified, and explicit authenticated operator
    confirmation is recorded.
-   The USB laptop utility retains verified archives until an authorized operator deletes them. No automatic age-based deletion.
-   Laptop utility low-storage behavior: warn and block new downloads if necessary; do not silently delete recordings or incomplete archives.
-   No automatic cloud backup in V1.
-   USB laptop export success requires destination write success and full archive verification. Export does not itself authorize device-side deletion/reclamation.
-   Retain audit events according to the approved audit-retention
    policy; ECG reclamation must not silently erase device-level or
    cross-session audit events.

### Storage feasibility warning

At 250 samples/second/channel and 3 bytes/sample, three channels
generate approximately 2,250 bytes/second, or 5.832 GB over 30 days
before metadata/overhead. One channel generates approximately 1.944 GB.
The current single-device 8-Gbit NAND baseline does not meet 30-day raw
retention. Thirty days is not a V1 hard limit or release guarantee. Keep
retention calculations visible and measure actual usable capacity. A
future work item will benchmark lossless compression and evaluate its
retention benefit; no compression ratio may be assumed for product claims.
The storage architecture must support versioned encoding identifiers,
per-record payload lengths, RAW24 fallback, and decoder compatibility so
lossless compression can be added later without changing BLE/USB transport
framing or losing the ability to export the stored representation.

## 7. Timing and continuity

-   Canonical timestamps use 64-bit Unix epoch seconds, with UTC
    semantics.
-   Sample sequence counters and the nominal 250 SPS rate represent
    sub-second ordering/timing; sample-clock stability must be
    characterized.
-   Stored blocks carry timestamp anchors and sequence counters.
-   Explicit gap/segment events are required; never silently fill gaps
    or present reconstructed values as original samples.
-   RTC must preserve time through the target 1--2 hour battery removal
    interval; this must be validated.
-   RTC validity checks include status, plausible date/time, and
    continuity indicators.
-   Only an authorized operator may correct device time through a
    validated operation.
-   Preserve old/new time values and event sequence for clock
    corrections where feasible.
-   `TIME_SOURCE_UPDATED` and similar metadata flags have been proposed
    but are not confirmed field assignments.

## 8. Battery and power

-   Evaluate CR2450 versus CR2477; no final battery or runtime target is
    confirmed.
-   Measure power for acquisition, NAND activity, BLE streaming,
    idle/wait, export, LED and RTC backup.
-   Establish low-battery warning and critical stop thresholds through
    load testing, including voltage droop.
-   At critical voltage, stop acquisition safely before sampling/data
    integrity is threatened, finalize where possible, log fault, and
    enter low-power state.
-   After charging or battery replacement, automatically resume the same
    valid assignment only after all required recovery checks pass. RTC
    invalidity, expiry/revocation, unresolved duration, and critical
    faults block automatic resume; RTC-fault recovery requires
    authorized time restoration and explicit resume.
-   Validate how much energy remains for final NAND writes and
    power-failure recovery.

## 9. LED and device status

-   Use documented blink patterns for major statuses/faults; do not rely
    on color alone.
-   Show highest-priority active condition while logging all
    simultaneous conditions.
-   Provide a recognizable periodic pulse while recording.
-   Critical fault indication remains latched until cleared by the
    defined recovery process.
-   Android dashboard includes recording state, prescription
    validity/expiry, battery, storage, contact/lead quality, BLE
    connection, device health, and active faults.
-   Android provides in-app alerts plus system notifications for
    important events, subject to OS permissions/restrictions.
-   Maintain persistent timestamped, categorized event history.
-   Indicate stale status when disconnected; distinguish active faults
    from historical events.

## 10. Android application requirements

-   Minimum Android version: Android 12 or later.
-   Support a defined list of validated phone models; do not claim
    universal Android compatibility.
-   Test a representative matrix for BLE connect/reconnect, screen-off
    behavior, notifications, waveform display, QR scanning and secure
    storage.
-   Live waveform is foreground-first. Background status/connectivity
    should be maintained only where Android permits. Screen-off may stop
    waveform rendering; local device recording continues.
-   Reconnect automatically within bounded policy to an already
    authorized device, but never resume recording merely on reconnect.
-   App locks after 5 minutes of inactivity and hides sensitive
    screens/data.
-   App lock does not stop or pause device recording.
-   Require authentication at login, after inactivity, and before every
    sensitive action.
-   Use secure Android storage for sensitive data/keys; biometrics may
    be a convenience, not the sole recovery path.
-   USB laptop utility retains verified archives until authorized deletion. Require explicit data-deletion permission and audit deletion.
-   When laptop storage is low, warn and block new downloads if needed; no silent deletion.
-   No automatic cloud backup in V1.
-   Show waveform gaps and signal-quality annotations; do not draw
    continuous lines across missing samples.
-   Distinguish streaming gaps from device acquisition gaps.
-   No disease detection or diagnostic claims in V1.

## 11. USB and laptop export

-   BLE is limited to live ECG monitoring, device status/events, and authorized control in V1. Bulk historical ECG export is USB-only; stored samples must not be replayed as live data after BLE reconnect.

-   Direct USB export to laptop/PC is a product requirement.
-   Export only while acquisition is stopped.
-   nRF52840 supports native USB Full Speed; final PCB routing,
    connector, and board-level USB implementation must be verified.
-   Use a custom vendor-specific USB protocol over native USB Full Speed
    if the selected PCB routes the interface; verify host compatibility
    and measured throughput.
-   Laptop utility target platforms: Windows, Linux, macOS; native
    package/installer per OS, offline export and verification, manual
    verified updates, avoid admin privileges where feasible.
-   Vendor-specific USB interface and dedicated laptop utility are
    intended.
-   Local operator authentication and device/utility challenge-response
    are required for the intended product.
-   Reclamation requires explicit authorized confirmation in the laptop
    utility.
-   No shared hardcoded secrets.
-   Custom USB export protocol is selected. Endpoint framing,
    authentication handshake, board routing, and host implementation
    remain to be specified and tested.

## 12. Firmware update and production security

-   Intended product requires signed firmware verification and
    anti-rollback policy.
-   Update paths: BLE and authorized service update, subject to
    hardware/bootloader feasibility.
-   No updates during active recording; stop safely first.
-   Verify package signature, compatibility, version policy and package
    integrity before install.
-   Require explicit per-update confirmation with current/target
    version, package identity, verification status and warnings.
-   Interrupted updates must recover known-good firmware or controlled
    recovery mode while preserving ECG data.
-   Preserve prior storage format readability; no destructive migration
    during update.
-   Post-update validation includes firmware integrity/version, RTC,
    NAND recovery/access, AFE communication and critical health checks.
-   Updates authorized only for Service Technician or explicitly
    designated update administrator.
-   Audit update authorization, checks,
    start/progress/completion/failure/recovery/rollback/cancellation.
-   Engineering and production builds are separate. Production must not
    silently enable demo bypasses.
-   Engineering mode uses non-identifying test data only.
-   Production transition requires authorized manufacturing/service
    lock-down and verification of production firmware, signing/recovery,
    credentials, debug policy and self-tests.
-   Debug access may be enabled for authorized engineering;
    production-intended devices restrict/lock debug using supported
    hardware mechanisms.
-   Do not assume dual-image update is feasible until internal flash and
    bootloader constraints are assessed.

## 13. V1 demo acceptance

Confirmed approach: 1. Demonstrate one-lead acquisition first, then
assess three-lead feasibility. 2. Demonstrate full recording lifecycle:
authorized start, NAND recording, stop/finalization, reset recovery,
safe interruption handling. 3. Demonstrate BLE live streaming plus
verified stored-data export. Track USB separately if not ready. 4.
Demonstrate implemented core security controls and document deferred
production security gaps; use non-identifying test data. 5. Provide live
demonstration plus recorded test evidence, logs, known limitations and
outstanding issues. 6. Define functional requirements first,
characterize hardware, then set numerical thresholds before formal
acceptance. 7. Cover all critical areas: ECG acquisition/continuity,
live stream, NAND recording/recovery, export integrity and security
enforcement. 8. Record failures, fix and retest; do not silently waive
requirements.

The final mandatory-test gate and formal exception-approval process
remain open.

## 14. Requirements status and change control

Each requirement should carry: - Unique ID - Requirement statement -
Status: Confirmed / Proposed / Open / Deferred / Not applicable to V1 -
Source decision/reference - Verification method - Dependencies and
risks - Owner/milestone when assigned

Do not silently convert proposals into confirmed decisions. Any change
to recording, expiry, data retention, authorization, recovery, or export
reclamation rules requires a cross-document consistency review.

## 15. Known open items

-   Final battery choice and runtime targets.
-   Actual AFE/electrode topology and validated 3-lead configuration.
-   NAND driver, ECC, bad-block/wear-management implementation.
-   Binary record layout, commit protocol, CRC variant/coverage and
    archive schema.
-   BLE command/frame format, notification rate, payload sizing,
    transfer protocol and error codes.
-   USB architecture, host protocol and laptop utility implementation.
-   Cryptographic algorithms, key custody, credential storage and
    root-key compromise recovery.
-   Operator authorization validity periods and offline revocation
    policy.
-   Exact fault thresholds, LED timings/priorities and contact debounce
    thresholds.
-   Quantitative acceptance thresholds after characterization.
-   Exact validated phone models.
-   Mandatory-test acceptance gate and exception approval.
-   Regulatory/market requirements, clinical validation, and
    intended-use claims for any future production release.
