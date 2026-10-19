# HALTER BLE Interface Control Document (ICD)

**Document ID:** HALTER-BLE-ICD-001  
**Version:** 0.2  
**Status:** Draft baseline for firmware/app implementation  
**Date:** 2026-10-19  
**Scope:** HALTER nRF52840 firmware ↔ Android patient/service applications

> This document defines the initial BLE application protocol. Items explicitly marked **OPEN** must not be replaced with invented production security behavior. Implement the transport and schema so those items can be integrated without redesigning the wire protocol.

## 1. Purpose and baseline

HALTER BLE supports:
- Device identity and capability discovery.
- Device status and event notifications.
- Live ECG streaming at a target of 250 samples/second/channel.
- Authenticated, authorized commands appropriate to the connected app role.
- Protocol version/capability negotiation and explicit error responses.

Local ECG acquisition and NAND recording are independent of BLE connectivity. BLE is a transport copy, not the authoritative recording. If BLE cannot keep up, the device preserves local recording and reports a live-stream gap; it must not silently imply that the live display is complete.

**Transport decision:** GATT-only for the initial version. Use notifications for device-to-app streaming/status and acknowledged writes for app-to-device commands. Do not add L2CAP CoC in V1. The protocol is transport-layered so bulk transport can be added later if measured requirements justify it.

**Stored-record export (confirmed V1 decision):** BLE is for live ECG monitoring, device status/events, and authorized control. Bulk historical ECG export is USB-only in V1 using the custom service protocol. BLE does not transfer historical recordings or replay stored samples after reconnect. BLE live-stream delivery must never authorize NAND reclamation. Any later change requires a controlled architecture decision and updated interface contract.

## 2. BLE GATT service

Use one 128-bit custom HALTER service initially. UUIDs below are proposed project UUIDs and must be reserved in the source repository; do not change them after the app/firmware contract is released without a protocol revision.

| Attribute | Proposed UUID | Properties | Purpose |
|---|---|---|---|
| HALTER Service | `6f3a0001-8d7b-4c21-a5e2-3b7f00000000` | Primary service | HALTER application protocol |
| Command RX | `6f3a0002-8d7b-4c21-a5e2-3b7f00000000` | Write | App sends one command frame or fragment |
| Command Result TX | `6f3a0003-8d7b-4c21-a5e2-3b7f00000000` | Indicate | Firmware returns command result |
| Live ECG TX | `6f3a0004-8d7b-4c21-a5e2-3b7f00000000` | Notify | Live ECG data frames |
| Device Status | `6f3a0005-8d7b-4c21-a5e2-3b7f00000000` | Read, Notify | Current compact device status |
| Event TX | `6f3a0006-8d7b-4c21-a5e2-3b7f00000000` | Notify | Event/fault notifications |
| Capabilities | `6f3a0007-8d7b-4c21-a5e2-3b7f00000000` | Read | Protocol/device capabilities |

Use the standard Device Information Service separately if useful. Do not put patient names or other direct identifiers into advertising data. Advertising data should expose only a non-sensitive product identifier and service UUID.

## 3. Connection and MTU policy

1. Connect and establish the required encrypted BLE link before exposing protected characteristics.
2. The Android app should request ATT MTU 247 where supported.
3. Preferred ATT MTU is 247. The protocol must size ECG frames to the negotiated MTU.
4. Minimum supported ATT MTU for live streaming is 64. At smaller MTUs, return `ERR_MTU_TOO_SMALL` for live-stream start; status and control commands may still be used if they fit.
5. At MTU 247, a 23-byte ECG header plus 24 three-channel sample frames (216 bytes) totals 239 bytes, within the 244-byte maximum ATT notification value.
6. At lower supported MTUs, reduce samples per frame to fit. For three channels at MTU 64, four sample frames (36 bytes) plus the 23-byte header totals 59 bytes, within the 61-byte ATT notification value.
7. Do not assume that requesting MTU 247 guarantees that it was negotiated. Read and use the effective MTU.
8. Firmware must bound all queues. If notifications are congested, drop/skip live-stream frames only with explicit sample-index discontinuity reporting; do not drop local recorded samples.

Connection interval, PHY, data length extension, and preferred connection parameters are **OPEN for bench measurement**. Use Android-compatible defaults first; optimize power/latency after measurement.

## 4. Common encoding rules

- Multi-byte integer fields use **little-endian** encoding.
- Structures are serialized field-by-field; do not transmit compiler-native C structs.
- Reserved bits/bytes must be zero when sent and ignored only where the version rules permit.
- Every frame has a defined version and length. Reject invalid lengths before accessing payload fields.
- Do not use a CRC as authentication or confidentiality.
- Time uses UTC Unix epoch semantics when marked valid. Sample order and intervals use the 64-bit sample index and are not derived from wall-clock corrections.
- Device and session identifiers are opaque byte strings; no patient name is transmitted.
- Signed 24-bit ECG samples use three-byte little-endian two's-complement representation. Channel order is provided by capabilities/configuration and must be fixed for a given format version.

## 5. Command frame

A command is sent through Command RX using a GATT Write Request. The ATT write response only confirms the GATT write; the application-level result is returned separately through Command Result TX as an indication.

### 5.1 Command header (10 bytes)

| Offset | Size | Field | Meaning |
|---:|---:|---|---|
| 0 | 1 | `protocol_major` | Major protocol version; initial value 1 |
| 1 | 1 | `protocol_minor` | Minor protocol version; initial value 0 |
| 2 | 2 | `opcode` | Command identifier |
| 4 | 4 | `request_id` | Client-generated request identifier |
| 8 | 2 | `payload_length` | Payload bytes following header |

Payload length must match the actual frame length. Initial target maximum logical command size is 512 bytes. If a command exceeds the negotiated characteristic write capacity, use the application-fragmentation procedure in section 5.4. Reassembly must be bounded and time-limited.

### 5.2 Command-result header (12 bytes)

| Offset | Size | Field | Meaning |
|---:|---:|---|---|
| 0 | 1 | `protocol_major` | 1 |
| 1 | 1 | `protocol_minor` | 0 |
| 2 | 2 | `opcode` | Echo of request opcode |
| 4 | 4 | `request_id` | Echo of request ID |
| 8 | 2 | `result_code` | Stable application result/error code |
| 10 | 2 | `payload_length` | Result payload bytes following header |

A command result must be sent for every well-formed command, including failures. Indications may be retried by the BLE stack; the app must deduplicate by `request_id`. For long-running operations, return an initial accepted/in-progress result and emit a later completion event/result correlated to the request ID.

### 5.3 Initial opcode registry

| Opcode | Name | Role/notes |
|---:|---|---|
| `0x0001` | `GET_CAPABILITIES` | Read capabilities; read characteristic is also available |
| `0x0002` | `GET_STATUS` | Return current status snapshot |
| `0x0003` | `SUBSCRIBE_LIVE` | Request live stream; requires role authorization and valid state |
| `0x0004` | `UNSUBSCRIBE_LIVE` | Stop sending live stream only; does not stop local recording |
| `0x0005` | `GET_EVENT_HISTORY` | Authorized bounded event-history retrieval; exact paging payload TBD |
| `0x0010` | `GET_RECORDING_STATE` | Return authoritative firmware state |
| `0x0011` | `START_RECORDING` | Only if permitted by the role policy and all device/authorization checks pass |
| `0x0012` | `PAUSE_RECORDING` | If supported by the final lifecycle policy; closes current segment |
| `0x0013` | `RESUME_RECORDING` | Explicit resume; all recovery and authorization gates apply |
| `0x0014` | `STOP_RECORDING` | Finalizes the session; must not bypass policy |
| `0x0020` | `GET_TIME_STATUS` | Return RTC validity and current time anchor |
| `0x0021` | `SET_TIME` | Service-only, authenticated, audited; only through approved time-correction workflow |
| `0x0030` | `GET_CONFIGURATION` | Read non-secret active configuration |
| `0x0031` | `SET_CONFIGURATION` | Service-only; reject while recording unless a specific transition is approved |
| `0x0040` | `AUTH_SESSION_START` | Entry point for the approved application authorization protocol; crypto payload **OPEN** |
| `0x0041` | `AUTH_SESSION_FINISH` | Completion of the approved application authorization protocol; crypto payload **OPEN** |
| `0x0050` | `GET_PRESCRIPTION_STATUS` | Return status/validity, not signing secrets |
| `0x0051` | `PROVISION_PRESCRIPTION` | Service-authorized; signed prescription validation required |
| `0x0060` | `GET_TRANSFER_STATUS` | Status only; V1 BLE does not transfer historical recordings |
| `0x0061` | `AUTHORIZE_RECLAMATION` | **Disabled over BLE in V1** unless a later approved transfer/reclamation contract is implemented |
| `0x0070` | `GET_FIRMWARE_INFO` | Read version and security version |
| `0x0071` | `REQUEST_FOTA` | Not implemented until the FOTA transport/security design is approved |

Command opcodes are reserved as the initial registry. Role permissions and any command whose product semantics are not yet finalized must be enforced in firmware and must not be guessed by the app.

### 5.4 Command fragmentation

For logical commands larger than the current GATT write value, use a fragment envelope:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 1 | Fragment protocol version (1) |
| 1 | 1 | Flags (`START`, `END`; all other bits zero) |
| 2 | 2 | Transfer ID |
| 4 | 2 | Fragment index, starting at zero |
| 6 | 2 | Total logical command length |
| 8 | variable | Fragment bytes |

Only one command reassembly may be active per connection. Maximum reassembled size is 512 bytes; timeout is 5 seconds. Reject inconsistent transfer IDs, duplicate fragments with conflicting contents, out-of-range lengths, and incomplete reassembly. The complete reassembled command must pass the common command header checks. These values are initial candidates and require app/firmware test coverage.

## 6. Live ECG frame

The Live ECG TX characteristic carries one complete ECG frame per notification. No separate per-notification ACK is required for live streaming; sample indexes expose gaps.

### 6.1 Header (23 bytes)

| Offset | Size | Field |
|---:|---:|---|
| 0 | 1 | `frame_version` (1) |
| 1 | 1 | `frame_type` (1 = ECG samples) |
| 2 | 2 | `flags` |
| 4 | 4 | `stream_id` |
| 8 | 4 | `packet_sequence` |
| 12 | 8 | `first_sample_index` |
| 20 | 1 | `sample_count` |
| 21 | 1 | `channel_count` |
| 22 | 1 | `sample_format` (1 = signed 24-bit little-endian) |
| 23 | variable | Payload: sample-major, then channel-major, signed 24-bit samples |

Payload length is inferred from the notification value length minus 23 bytes. The parser must validate that the payload length is divisible by `3 * channel_count` and equals `sample_count * channel_count * 3`.

`first_sample_index` is the index of the first sample frame, not the first individual channel sample. Increment it by `sample_count` for the next contiguous frame. `packet_sequence` increments for every emitted frame within a `stream_id`. The device starts a new `stream_id` on each new live-stream subscription/restart.

Flags:
- bit 0: sample gap immediately precedes this frame;
- bit 1: timing anchor has changed and the app should refresh the time mapping;
- all other bits reserved and zero in v1.

The device must not fabricate samples to fill a gap. The app should visibly distinguish live transport gaps from acquisition gaps reported by the device.

### 6.2 Batching

At MTU 247, target up to 24 three-channel sample frames per notification (216-byte payload). At smaller supported MTUs, choose the largest whole number of sample frames that fits:

`sample_count <= floor((ATT_MTU - 3 - 23) / (3 * channel_count))`

Never send a frame if `sample_count` computes to zero. For MTU 64 and three channels, send at most four sample frames per notification.

The device may send fewer samples to meet latency or scheduling requirements. Initial latency and batching policy must be measured on hardware; use 24 frames as the preferred maximum, not a mandatory fixed batch.

## 7. Time mapping

Live frames carry sample indexes, not a wall-clock timestamp on every packet. A time anchor is delivered through status/event data and contains:
- 64-bit `sample_index` at the anchor,
- 64-bit UTC Unix epoch seconds,
- sub-second component in microseconds or an explicitly specified fractional field,
- `time_valid` and `time_quality` fields.

The time-anchor payload layout is defined in `HALTER_BLE_Wire_Schema_v0.1.json`. The app maps sample indexes to time using the 250 SPS nominal rate and any validated timing corrections. Clock correction must not rewrite historical sample indexes/timestamps. If RTC is invalid, the device marks wall-clock time invalid and follows the established restricted-state policy.

## 8. Device status payload (v1 candidate)

Status is a snapshot, not an event history. Use a versioned, length-checked payload containing:

- payload version;
- monotonically increasing `status_sequence`;
- device state enum;
- recording/session/segment identifiers where applicable;
- lead mode and lead/contact status bitmask;
- battery percentage when valid and battery warning state;
- storage health state and coarse remaining-capacity/recording-time estimate when available;
- RTC validity and time quality;
- active fault severity and fault code;
- current BLE live-stream state.

Do not expose secrets, prescription signing data, or patient names. Field widths and V1 status enums are defined in `HALTER_BLE_Wire_Schema_v0.1.json`; reserved fields must be zero on transmit.

## 9. Event notification payload (v1 candidate)

Events are notifications and are not guaranteed to reach a disconnected app. Persistent event history is authoritative for later authorized retrieval. A v1 event uses the exact fixed header and bounded event-data encoding in `HALTER_BLE_Wire_Schema_v0.1.json`; it includes:
- event schema version;
- event sequence;
- event code and severity;
- event source;
- timestamp validity/quality;
- session/segment identity if applicable;
- sample index if applicable;
- bounded event-specific payload.

Events include recording transitions, lead-off/reconnection, low/critical battery, storage warnings/full/stall, reset recovery, acquisition gaps, RTC faults/corrections, authorization outcomes, and export/reclamation outcomes. Do not log secrets. Critical events must be persisted where possible before reporting that persistence succeeded.

## 10. Initial result/error codes

| Code | Name |
|---:|---|
| `0x0000` | `OK` |
| `0x0001` | `ACCEPTED` |
| `0x0002` | `IN_PROGRESS` |
| `0x0100` | `ERR_INVALID_LENGTH` |
| `0x0101` | `ERR_UNSUPPORTED_VERSION` |
| `0x0102` | `ERR_UNKNOWN_OPCODE` |
| `0x0103` | `ERR_INVALID_ARGUMENT` |
| `0x0104` | `ERR_DUPLICATE_REQUEST` |
| `0x0200` | `ERR_NOT_AUTHENTICATED` |
| `0x0201` | `ERR_NOT_AUTHORIZED` |
| `0x0202` | `ERR_AUTH_EXPIRED` |
| `0x0203` | `ERR_REPLAY_DETECTED` |
| `0x0300` | `ERR_INVALID_STATE` |
| `0x0301` | `ERR_PRESCRIPTION_INVALID` |
| `0x0302` | `ERR_RTC_INVALID` |
| `0x0303` | `ERR_CRITICAL_FAULT` |
| `0x0304` | `ERR_STORAGE_NOT_READY` |
| `0x0305` | `ERR_STORAGE_FULL` |
| `0x0400` | `ERR_MTU_TOO_SMALL` |
| `0x0401` | `ERR_BUSY` |
| `0x0402` | `ERR_TIMEOUT` |
| `0x0403` | `ERR_UNSUPPORTED_CAPABILITY` |
| `0x0500` | `ERR_INTERNAL` |

Codes are stable identifiers; human-readable strings belong in the app. Never include secret material in an error payload.

## 11. Connection/session behavior

1. Connect and establish encrypted link.
2. Read capabilities and protocol version.
3. Subscribe to Command Result indications and status/event notifications.
4. Complete the approved application authorization flow before privileged commands.
5. Read current status and time validity.
6. Request live ECG streaming when authorized and when negotiated MTU is sufficient.
7. On BLE disconnect, stop live transmission but continue local acquisition/recording if otherwise safe.
8. On reconnect, establish a new security/application session, read status again, and start a new `stream_id` from the current sample index. Do not replay historical samples as live.
9. Do not automatically resume a stopped recording merely because BLE reconnects.
10. Repeated command IDs within a connection must not execute an operation twice. Persistent commands need durable idempotency keys and stored results before success is reported.

## 12. Roles and authorization

The firmware is the authority for permissions. V1 role policy baseline (device-enforced):
- `PATIENT_APP`: read capabilities/status/time/prescription status and event history; subscribe/unsubscribe live; request start/pause/resume/stop only when the authorization claims and lifecycle policy explicitly permit it. It cannot set time/configuration, provision prescriptions, reassign a patient, authorize reclamation, or export historical ECG.
- `SERVICE_APP`: patient-app read/live permissions plus configuration, approved time correction, prescription provisioning, diagnostics and other explicitly authorized service operations. It cannot perform bulk historical export over BLE or authorize reclamation over BLE in V1.
- `FACTORY_TOOL`: manufacturing/provisioning-only functions, disabled in production unless explicitly enabled through the approved factory trust path.

The firmware checks permissions from authenticated authorization claims, not merely a client-provided role string. A client role label is never proof of authorization. Patient app must not perform manual stored-data synchronization, patient reassignment, or reclamation. BLE bonding alone is not operator authorization.

**OPEN (production security gate):** credential provisioning, cryptographic algorithms, challenge-response messages, key rotation/revocation, offline authorization policy, and precise signed authorization-claim encoding. Implement a replaceable authorization interface and a clearly isolated test-only fake provider; do not invent production cryptography or hard-coded credentials.

## 13. Security requirements

- Require encrypted BLE with the approved pairing/security configuration.
- Require application-level authorization for privileged commands.
- Use request IDs plus a session anti-replay counter/nonce defined by the approved security design.
- Treat device-side authorization as mandatory even when the app hides unavailable actions.
- Do not reuse application security context across reconnect/reset.
- Do not transmit patient names, credentials, or private keys in cleartext.
- CRC and BLE link-layer integrity are not substitutes for application authentication or archive encryption.

The exact authenticated-session payload is intentionally not frozen until the production security/provisioning design is approved.

## 14. Verification requirements

Implement automated protocol tests for:
- serialization/deserialization and byte order;
- invalid/truncated/oversized frames;
- unsupported versions and opcodes;
- sample-count/payload-length mismatch;
- one- and three-channel sample decoding;
- MTU-dependent batching at MTU 247, 185, 64, and below 64;
- packet sequence gaps, duplicate frames, stream-ID changes, and sample-index discontinuities;
- command duplicate/replay handling and invalid state transitions;
- notification congestion while local recording remains intact;
- disconnect/reconnect without historical replay or unintended recording resume;
- status/event behavior with invalid RTC and active faults;
- patient/service role enforcement;
- negotiated throughput and power use at 250 SPS/channel.

## 15. Open items before BLE protocol freeze

1. Capabilities, status, event, time-anchor, and core command field layouts are specified in `HALTER_BLE_Wire_Schema_v0.1.json`; extend the schema only through a versioned protocol change.
2. Confirm role permissions for start/pause/resume/stop commands against the final lifecycle state machine.
3. Approve the application authorization and cryptographic handshake; do not implement guessed crypto.
4. Historical ECG export over BLE is out of scope for V1; USB is the sole bulk historical-export path.
5. Measure negotiated MTU, connection parameters, notification throughput, latency, and power on the actual Android phone and nRF52840 board.
6. Validate UUID allocation in the repository before releasing the contract.
7. Validate command fragmentation against the machine-readable schema and use nanoseconds for the time-anchor sub-second field.

**Implementation sequence:** First implement UUID/service definitions, codecs from `HALTER_BLE_Wire_Schema_v0.1.json`, command/result framing, capabilities/status/event parsing, and host-side tests. Then implement live ECG framing and a simulated GATT transport. Integrate real Zephyr GATT and Android only after the repository and board target are verified. Keep the authentication backend behind an interface until the production security protocol is approved.
