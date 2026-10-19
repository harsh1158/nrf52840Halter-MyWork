# HALTER Interface Contracts --- Firmware, Android, Archive and USB

> **Revision note v0.2:** Updated to the current architecture decisions
> as of 2026-10-19. Where this document conflicts with the Architecture
> Decision Register or Storage Format Specification, the newer approved
> architecture baseline governs; unresolved items remain open rather
> than assumed complete.

**Document ID:** HALTER-IFC\
**Version:** 0.2\
**Status:** Contract requirements baseline; BLE wire schema and USB transport framing have draft controlled specifications\
**Purpose:** Establish cross-component invariants before selecting exact
byte-level formats.

## 1. Contract status

This document records confirmed behavior and required interface
properties. It does **not** invent a BLE GATT layout, command opcode
values, byte offsets, CRC polynomial, cryptographic encoding, NAND page
layout or USB framing. Those require explicit architecture decisions and
hardware validation.

## 2. Authority and trust boundaries

-   Firmware is authoritative for recording state, prescription
    validity, RTC validity, storage-full behavior, critical faults and
    state transitions.
-   Android submits authenticated requests and displays
    firmware-reported state; it cannot override device policy.
-   BLE bonding does not equal operator authorization.
-   Privileged actions require authenticated operator authorization
    evidence and firmware-side permission enforcement.
-   USB laptop utility must authenticate the operator and use
    device/utility challenge-response for intended-product export.
-   Device NAND is authoritative for locally recorded ECG until an
    archive is fully exported, verified and reclamation is explicitly
    authorized.
-   Android archive verification does not automatically authorize source
    deletion or device reclamation.

## 3. Shared identity and time semantics

Shared data structures need fields or equivalent representation for: -
Unique device ID - Pseudonymous patient/monitoring record ID - Session
ID - Segment ID or segment sequence - Transfer ID - Archive format
version - Lead configuration - Sampling rate (250 samples/second/channel
target) - 64-bit Unix epoch seconds, UTC semantics - Sample sequence
counter - Event/record sequence - Integrity metadata - Explicit
state/status and error code

Exact field widths, byte offsets, counter rollover and serialization are
open.

## 4. Recording state and command semantics

### 4.1 Required commands/workflows

The protocol must represent authorized requests equivalent to: - Read
status - Read device identity/capabilities - Provision/validate signed
prescription - Start recording - Pause recording with reason code -
Resume recording with reason code - Stop/finalize recording - Request
prescription extension - Correct/validate RTC through authorized
workflow - Read session/segment metadata - Start/continue/cancel
stored-data transfer - Verify archive/transfer state - Explicitly
authorize reclamation for a particular verified session - Read
event/audit history where authorized - Perform authorized firmware
update - Pair/re-authorize/replace phone through controlled workflow

Exact opcode names and wire encodings are not confirmed.

### 4.2 State-transition invariants

-   Invalid state transition returns a state-specific error and does not
    change state.
-   Start requires valid prescription/time, authorized operator, device
    health, patch/contact validation and storage readiness.
-   Pause closes the current segment but leaves the session resumable
    only if all policy prerequisites remain valid.
-   Resume creates a new segment in the same session after all checks
    pass.
-   Stop finalizes the session and prevents resuming that session.
-   BLE reconnect never resumes recording automatically.
-   Invalid RTC during active acquisition causes immediate stop.
-   Storage full or critical data-integrity/hardware fault causes safe
    stop.
-   Expiry cannot be bypassed by reset, battery removal, clock
    correction or reconnection.

## 5. Security, authentication and replay

-   Intended product requires authenticated encrypted BLE.
-   Privileged messages require authentication and anti-replay
    sequencing.
-   A stale/repeated command must not execute twice.
-   Duplicate request handling should return the original result where
    possible.
-   Persistent operations such as prescription extension and reclamation
    need durable idempotency/transaction handling beyond a volatile
    session cache.
-   Session security context must not be reused across reconnect/reset.
-   Device must independently verify permissions.
-   Separate trust roots/keys are required for prescription signing,
    operator authorization, and firmware signing.
-   No shared hardcoded secret.
-   Exact algorithms, key provisioning, message authentication encoding,
    nonce/sequence handling, and credential recovery remain open.

## 6. BLE protocol reference

The initial BLE transport and candidate wire protocol are defined in `HALTER_BLE_Interface_Control_Document_v0.2.md`. The baseline is GATT-only, with command writes, result indications, live ECG notifications, status, events, capability discovery, and MTU-aware framing. Confirmed V1 boundary: BLE supports live monitoring and authorized control only; bulk historical ECG export is USB-only. Historical ECG is not replayed over BLE after reconnect. Draft machine-readable BLE payload layouts are in `HALTER_BLE_Wire_Schema_v0.1.json`; production authorization/cryptographic handshake remains open and must not be invented.

## 6. Live ECG stream contract

-   Stream sample values for the active supported lead/channel
    configuration plus device status.
-   Target sampling rate is 250 samples/second/channel.
-   If BLE cannot sustain the stream, preserve local recording and
    explicitly report live-stream gaps.
-   Stream gap and acquisition gap must be distinct event/status
    semantics.
-   Sample sequence counters support detection of
    missing/duplicate/out-of-order samples.
-   Status should cover battery, storage, lead/contact quality,
    recording state, connection state and faults where available.
-   Exact notification rate, framing, MTU strategy, buffering, latency
    targets, channel encoding and timestamp anchoring are open.

## 7. Stored-data transfer contract

-   Stored transfer is allowed only while acquisition is stopped.
-   One active stored-recording transfer per device.
-   Each transfer uses stable session/archive/transfer identity.
-   Interrupted transfer resumes from the last verified chunk after
    validating identity and received data.
-   Chunk verification and complete archive verification are separate
    checks.
-   Incomplete destination is temporary/unverified.
-   Failed/incomplete transfer does not make source data eligible for
    reclamation.
-   Reclamation requires complete verified archive plus explicit
    authenticated operator confirmation for the specific session.
-   CRC is for accidental corruption detection only, not authentication
    or confidentiality.
-   USB framing, chunk sizing, retry rules, resume metadata, CRC coverage and archive stream rules are specified as a draft in `HALTER_USB_Interface_Control_Document_v0.1.md`; authentication cryptography and archive encryption remain open.

## 8. Canonical archive requirements

Canonical export is a versioned binary archive. Optional readable export
such as CSV may be generated separately.

Archive metadata must preserve, at minimum: - Device identity -
Pseudonymous patient ID - Session and segment identity - Lead
configuration and sample rate - Timestamp anchors and sequence
counters - Gap/segment boundaries - Contact-quality events - Relevant
recording/interruption metadata - Archive format version and integrity
metadata

Archive encryption is an intended-product requirement. Exact
cryptographic envelope, key provisioning, offline authorized decryption
and integrity/authentication design remain open. CRC alone is
insufficient for authenticity.

## 9. NAND record/recovery contract

-   Append-only log.
-   Record boundaries and commit marker/metadata must distinguish
    committed valid records from incomplete writes.
-   Recovery finds the last valid committed record and identifies
    incomplete/corrupt data.
-   Preserve the original data; do not silently overwrite unarchived
    recordings.
-   Audit retention must survive ECG reclamation according to the final
    audit-retention policy.
-   Candidate page format, embedded commit signature, CRC-32/IEEE, NAND
    ECC handling, append-only allocation, and bad-block policy are
    documented in HALTER_Storage_Format_Spec_v0.4.md; validate all
    behavior on target hardware.

## 10. USB/laptop contract

-   USB export is required. A custom vendor-specific USB protocol is
    selected on nRF52840 native USB Full Speed, subject to board-routing
    verification. USB is the sole V1 path for bulk historical ECG export.
-   Candidate architectures must be compared before selection.
-   Laptop utility targets Windows, Linux and macOS with offline
    export/verification and native packages.
-   Use a vendor-specific USB interface and dedicated utility unless
    architecture review selects otherwise.
-   Local operator authentication and device/utility challenge-response
    are required for intended product.
-   Utility requires explicit confirmation before reclamation.
-   Custom driver installation may be required; minimize privileges
    where feasible.
-   USB hardware, endpoint/interface, framing, driver, device identity,
    throughput, resume and credential provisioning remain open.

## 11. Event and error contract

-   Events need category/severity, event sequence, time where valid,
    source, relevant session/segment/transfer identity, and a stable
    error/event code.
-   Event history must distinguish active fault from historical event.
-   Relevant events include recording transitions, expiry, RTC
    faults/corrections, contact loss/recovery, BLE disconnect/reconnect,
    acquisition gaps, NAND faults/recovery, authorization outcomes,
    export/verification/reclamation, firmware update outcomes and phone
    replacement.
-   Do not log credentials or secrets.
-   If RTC is invalid, represent event time as invalid/uncertain rather
    than inventing trusted timestamps.
-   Exact event IDs, error codes, severity table, payload schema and
    retention rules are open.

## 12. Versioning and compatibility

-   Protocol and archive formats must be versioned.
-   Firmware updates must preserve reading of supported older
    NAND/archive formats.
-   If a version is unsupported, preserve original data and block
    destructive operations.
-   Document backward/forward compatibility and regression tests before
    production release.
