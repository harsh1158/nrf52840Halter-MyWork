# HALTER Android Application Software Requirements Specification

> **Revision note v0.3:** Updated 2026-10-19 to align with confirmed Decision A214. BLE is for live monitoring/status/events/authorized control; USB is the sole V1 path for bulk historical ECG export. Exact security handshake and hardware compatibility remain open.

**Document ID:** HALTER-ANDROID-SRS\
**Version:** 0.3\
**Status:** Draft baseline --- UI, security, and interface design required\
**Platform:** Android 12 or later; defined list of validated phone
models

## 1. Purpose

The Android app configures and controls HALTER through authorized workflows, displays live ECG and technical status, and presents event history. In V1 it does not download historical ECG archives; bulk historical export and archive verification are performed by the dedicated USB laptop utility. It does not diagnose disease or claim clinical validity in V1.

## 2. Platform and compatibility

-   **AND-PLAT-001:** Minimum supported Android version is Android 12.
-   **AND-PLAT-002:** Maintain a defined list of validated phone models.
-   **AND-PLAT-003:** Test a representative device matrix for BLE
    connection/reconnection, screen-off behavior, notifications,
    waveform rendering, QR scanning, and secure storage.
-   **AND-PLAT-004:** Document device-specific limitations; do not claim
    universal Android compatibility.
-   **AND-PLAT-005:** Account for Android permission and manufacturer
    background-execution restrictions.

## 3. Operator authentication and app security

-   **AND-SEC-001:** Use individual operator identities; no shared
    privileged accounts.
-   **AND-SEC-002:** Require authentication at login, after inactivity,
    and before every sensitive action.
-   **AND-SEC-003:** Lock the app after five minutes of inactivity and
    hide sensitive screens/data.
-   **AND-SEC-004:** App locking must not stop/pause device-side
    recording.
-   **AND-SEC-005:** Protect sensitive local data and credentials using
    Android secure storage and appropriate encryption.
-   **AND-SEC-006:** Biometrics may be offered as convenience but must
    not eliminate secure credential recovery.
-   **AND-SEC-007:** Enforce role/permission checks for prescription
    changes, export, deletion, reclamation, reassignment, firmware
    update, and other privileged actions.
-   **AND-SEC-008:** A BLE bond alone does not authorize privileged
    operations.
-   **AND-SEC-009:** Provide controlled phone replacement/recovery, with
    old authorization and bond revoked before the replacement is
    enabled.
-   **AND-SEC-010:** Do not log setup credentials, private keys,
    authentication secrets or unnecessary patient-identifying data.
-   **OPEN:** Exact inactivity semantics for screen-off/backgrounding,
    credential recovery details and operator authorization signing
    format.

## 4. Device identification and pairing

-   **AND-PAIR-001:** Support QR scanning for device identification and
    secure initial setup; barcode support may be added where required.
-   **AND-PAIR-002:** Compare scanned device identity with identity
    authenticated over BLE.
-   **AND-PAIR-003:** Reject unreadable, invalid or mismatched codes
    with a clear error and controlled retry/rescan.
-   **AND-PAIR-004:** Associate device with patient/monitoring record
    only after authenticated device verification and explicit authorized
    operator confirmation.
-   **AND-PAIR-005:** QR scan alone does not grant privileged
    permissions.
-   **AND-PAIR-006:** Use the setup credential only for initial
    pairing/setup; do not log or retain it in ordinary app storage.
-   **AND-PAIR-007:** Support authorized recovery for lost/damaged QR or
    compromised setup credential through service/credential rotation.

## 5. Prescription and recording workflows

-   **AND-REC-001:** Provide authorized operator workflows to
    view/provision prescription and request start, pause, resume, stop
    and extension.
-   **AND-REC-002:** Display firmware-reported authoritative recording
    state and reason for rejected requests.
-   **AND-REC-003:** Prescription includes start-by timestamp and
    duration; app must not imply that provisioning starts the duration.
-   **AND-REC-004:** Display prescription expiry/validity using local
    presentation of UTC/epoch time.
-   **AND-REC-005:** A start/resume request must not bypass firmware
    validation of prescription, RTC, patch/contact, device health or
    storage.
-   **AND-REC-006:** Pause/resume requires the relevant permission and
    reason code; optional note may be provided.
-   **AND-REC-007:** Reconnection must never be presented as
    automatically resuming acquisition.
-   **AND-REC-008:** Display clear state-specific errors for invalid
    operations.
-   **AND-REC-009:** Manual stop finalizes the session; paused sessions
    and segments must be represented distinctly.

## 6. Live ECG waveform and quality

-   **AND-ECG-001:** Display one clearly labeled waveform per lead in
    the active supported configuration.
-   **AND-ECG-002:** Use documented time and amplitude scales with
    controlled zoom/scale settings.
-   **AND-ECG-003:** Provide ECG-style grid with defined time/amplitude
    markings.
-   **AND-ECG-004:** Preserve raw sample values in source data; display
    processing must be documented.
-   **AND-ECG-005:** Never conceal missing or invalid data.
-   **AND-ECG-006:** Mark affected intervals and show gaps for
    missing/invalid samples.
-   **AND-ECG-007:** Clearly distinguish BLE stream gaps from device
    acquisition gaps.
-   **AND-ECG-008:** Do not draw continuous lines across missing samples
    as though data existed.
-   **AND-ECG-009:** Display contact/lead quality where reliably
    reported by firmware.
-   **AND-ECG-010:** V1 provides waveform and technical status only; no
    disease detection or diagnostic claim.
-   **AND-ECG-011:** Waveform rendering is foreground-first; screen-off
    may stop rendering while device-side recording continues.

## 7. Dashboard, notifications and event history

-   **AND-STATUS-001:** Main dashboard shows recording state,
    prescription validity/expiry, battery, storage, lead/contact
    quality, BLE connection, device health and active faults.
-   **AND-STATUS-002:** Provide in-app alerts and Android system
    notifications for important events, subject to OS permissions and
    restrictions.
-   **AND-STATUS-003:** Do not guarantee notification delivery or
    uninterrupted background connectivity.
-   **AND-STATUS-004:** Maintain persistent timestamped, categorized
    event history for recording transitions, connection interruptions,
    contact issues, faults and relevant operator actions.
-   **AND-STATUS-005:** Distinguish active faults from historical
    events.
-   **AND-STATUS-006:** Indicate when device status is stale due to
    disconnection.
-   **AND-STATUS-007:** Display event source/time where available and
    preserve the distinction between device-side and app-side events.
-   **AND-STATUS-008:** Device-side audit remains authoritative; Android
    history complements it and must not replace it.

## 8. Historical export boundary

-   **AND-DATA-001:** Android V1 does not download historical ECG recordings. Bulk historical export is USB-only through the dedicated laptop utility.
-   **AND-DATA-002:** Do not expose a BLE historical-download or backfill workflow. Do not replay stored samples as live ECG after reconnect.
-   **AND-DATA-003:** Android may display device-reported export/reclamation state where available, but must not claim that an archive was exported or verified by the Android app.
-   **AND-DATA-004:** Device-side reclamation remains a separate authenticated, audited service operation and must not be triggered by BLE live streaming or ordinary Android disconnect/reconnect.
-   **AND-DATA-005:** No automatic cloud backup in V1.

## 9. Android-local retention and storage

-   **AND-RET-001:** Protect app configuration, credentials and locally retained operational logs according to the approved Android security design.
-   **AND-RET-002:** Do not silently delete app data or device recordings to free phone storage.
-   **AND-RET-003:** App uninstall/credential loss must not be represented as having a guaranteed recovery path unless one is implemented and verified.
-   **AND-RET-004:** Historical archive retention, archive deletion and export audit records belong to the USB laptop utility workflow in V1, not Android. BLE does not download or replay historical ECG data.

## 10. Firmware update UI (where enabled)

-   **AND-OTA-001:** Restrict firmware update workflow to Service
    Technician or designated update administrator with explicit
    permission.
-   **AND-OTA-002:** Show current version, target version, package
    identity, compatibility, signature/version-policy status and
    warnings.
-   **AND-OTA-003:** Require explicit confirmation for every
    installation; no automatic installation.
-   **AND-OTA-004:** Show progress and final success/failure/recovery
    result.
-   **AND-OTA-005:** If transfer is interrupted, resume from a verified
    block where supported; incomplete package must not be installable.
-   **AND-OTA-006:** Firmware/device enforces security policy; UI
    visibility alone is insufficient.

## 11. Error handling and usability

-   Show actionable but non-sensitive errors for authentication,
    permission, BLE, device state, storage, archive verification, and
    update failures.
-   Never claim data is verified, exported, deleted or reclaimed until
    the authoritative operation confirms success.
-   Preserve session/segment identity, timestamps and gap information in
    display and export workflows.
-   Provide clear distinction between demo/engineering mode and
    production mode where device status exposes it.
-   Do not expose secrets in notifications or logs.

## 12. Verification

Test on the validated device matrix. Cover authentication and
permissions, inactivity lock, BLE reconnect, screen-off/background
behavior, waveform gaps, QR identity matching, live-stream gap handling, authorization, device state transitions, notification restrictions, and error handling. Verify that no Android BLE path downloads or replays historical ECG. Numerical performance
criteria are to be set after characterization.
