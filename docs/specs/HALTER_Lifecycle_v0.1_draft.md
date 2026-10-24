# HALTER Recording Lifecycle

**Document ID:** HALTER-LIFECYCLE-001
**Version:** 0.1 draft
**Date:** 2026-10-24
**Status:** Candidate. Implements Product Requirements s4, Firmware Architecture s6, decisions A101-A118, A108/A114/A159/A213. Code: `src/app/lifecycle.c`; tests: `tests/host/test_lifecycle.c`.

Authorization is **OPEN**: commands carry permission bits derived by the security layer from authenticated claims. Tests use a test-only "all permissions" set.

## 1. States

| State | Meaning | Acquisition |
|---|---|---|
| IDLE | No valid prescription | off |
| READY | Verified prescription provisioned, not started | off |
| RECORDING | Session running, segment `n` open | on |
| PAUSED | Manual pause; explicit authorized resume only | off |
| INTERRUPTED | Automatic stop; hold flags say why | off |
| FINALIZED | Manual stop or expiry; permanent | off |

Hold flags (INTERRUPTED, also block a PAUSED resume): RESET, STORAGE_FULL, BATTERY, RTC_INVALID, CRITICAL_FAULT, RECOVERY.

## 2. Commands (authorized)

| From | Command | Gates | To | Actions / events |
|---|---|---|---|---|
| IDLE, READY, FINALIZED | provision | SERVICE perm; prescription verified, duration > 0 | READY | persist |
| READY | start | START perm; now <= start-by (no grace); RTC valid; storage, battery, AFE, contact, health OK | RECORDING (segment 0) | start acq; expiry = now + duration; REC_STARTED |
| RECORDING | pause | PAUSE perm | PAUSED | stop acq; SEGMENT_CLOSED, REC_PAUSED |
| PAUSED, INTERRUPTED | resume | RESUME perm; no critical fault; not expired; RTC valid; if RTC fault: time restored; if storage full: reclamation done; all checks | RECORDING (segment + 1) | start acq; REC_RESUMED |
| RECORDING, PAUSED, INTERRUPTED | stop | STOP perm | FINALIZED | stop acq if running; REC_STOPPED |
| any | set time (restore) | SET_TIME perm | unchanged | TIME_CORRECTED; marks RTC fault restored; **expiry not extended** |
| INTERRUPTED | clear fault | SERVICE perm | INTERRUPTED (no resume) | persist |

## 3. Conditions (automatic)

| Condition | From | To | Notes |
|---|---|---|---|
| RTC invalid | RECORDING | INTERRUPTED (RTC_INVALID) | Immediate stop; RTC_INVALID event |
| Expiry (now >= expiry, RTC valid) | RECORDING, PAUSED, INTERRUPTED | FINALIZED | PRESCRIPTION_EXPIRED |
| Storage full | RECORDING | INTERRUPTED (STORAGE_FULL) | STORAGE_FULL_STOP |
| Critical battery | RECORDING | INTERRUPTED (BATTERY) | BATTERY_CRITICAL |
| Critical fault | RECORDING | INTERRUPTED (CRITICAL_FAULT) | Service clear required |
| Battery recovered | INTERRUPTED (BATTERY) | RECORDING if all resume gates pass | AUTO_RESUMED, else AUTO_RESUME_BLOCKED |
| Verified authorized reclamation | INTERRUPTED (STORAGE_FULL) | RECORDING if all resume gates pass | A114 |
| BLE disconnect / reconnect | any | unchanged | Never stops or resumes |

## 4. After reset (cause-dependent automatic resume)

| Stored state | Result |
|---|---|
| RECORDING | INTERRUPTED (RESET); resume automatically only if storage recovery complete, RTC valid, not expired, prescription valid, all checks pass; else AUTO_RESUME_BLOCKED |
| RECORDING, RTC invalid at boot | INTERRUPTED (RESET + RTC_INVALID): authorized restore + explicit resume |
| any active, expired | FINALIZED (PRESCRIPTION_EXPIRED) |
| PAUSED | PAUSED (manual pause blocks automatic resume) |
| INTERRUPTED (other holds) | unchanged; cleared only by its own rule |
| FINALIZED, READY, IDLE | unchanged; never restarted because power returned |

## 5. Forbidden transitions (tested)

- Start without verified prescription, after start-by, with invalid RTC, or with any failed check.
- Start from any state but READY; resume from RECORDING, READY, IDLE or FINALIZED.
- Resume after stop or expiry; any automatic resume after manual pause, manual stop, expiry, RTC fault, critical fault or incomplete recovery.
- Resume after RTC fault without authorized time restoration.
- Time correction extending an expiry.
- Any state change from BLE link events.
- Any command without its permission bit.

## 6. Persistence

16-byte checkpoint state (storage engine app state): state, hold flags (+ time-restored, reclamation-done), segment, session id, start epoch, expiry epoch. The prescription is stored separately (format of the signed envelope is OPEN).

## 7. Open items

- Pause/resume reason-code registry (reason codes are carried, not interpreted).
- Lead/contact validation thresholds and stability interval (OQ-018) feed `contact_ok`.
- Battery thresholds (OQ-009) feed BATTERY.
- Authorization claims and roles (OQ-015).
