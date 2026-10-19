# HALTER Implementation Readiness and Contract Checklist

**Version:** 0.1  
**Date:** 2026-10-19  
**Status:** Engineering gate checklist; not a declaration that tests have passed.

## 1. Scope and current disposition

The project can proceed with portable host-side implementation without another product decision. The first action in the real repository is a read-only audit of its structure, current build, SDK/toolchain, board target, DTS/overlays, and existing code. Do not overwrite working project files or assume this documentation bundle represents the actual repository.

## 2. Source-of-truth boundaries

| Concern | Authority | Boundary |
|---|---|---|
| Product behavior | `HALTER_Product_Requirements.md` and `HALTER_Embedded_SRS.md` | Product requirements take precedence over implementation convenience. |
| Architecture choices | `HALTER_Architecture_Decision_Register_v0.5.md` | Decisions are distinguished from validation evidence. |
| NAND page bytes/recovery | `HALTER_Storage_Format_Spec_v0.4.md` | Candidate physical format; validate with golden vectors and fault injection. |
| BLE bytes/commands | `HALTER_BLE_Wire_Schema_v0.1.json` plus `HALTER_BLE_Interface_Control_Document_v0.2.md` | JSON field offsets and lengths must match the prose ICD. |
| USB framing/export | `HALTER_USB_Interface_Control_Document_v0.1.md` | USB frames and archive stream must remain independent of NAND page layout. |
| Future codec work | `HALTER_Future_Work_Register_v0.1.md` | Compression is deferred; RAW24 fallback is mandatory. |
| Unresolved evidence/input | `HALTER_Open_Questions.md` | Never guess board-dependent or production-security details. |

If two documents conflict, do not silently pick one. Record the conflict, use the safer behavior, and update both the authoritative contract and its tests.

## 3. Cross-contract invariants

1. Acquisition uses the validated ADS1293 data-ready timing and 250 SPS/channel target; actual jitter and channel mapping require hardware evidence.
2. Local NAND is authoritative. BLE disconnect or notification loss must not silently lose locally committed ECG samples.
3. Live BLE reconnect creates a new stream at the current sample index; it never replays historical ECG.
4. USB bulk export is allowed only while acquisition is stopped. Transfer completion is not equivalent to reclamation authorization.
5. No unexported recording may be overwritten. Reclamation remains disabled until verified export, retention checks, authenticated authorization, and durable audit evidence all pass.
6. RAW24 is the canonical V1 stored sample representation. Compression must be explicitly versioned, independently decodable at bounded transaction boundaries, and fall back to RAW24. No assumed compression ratio.
7. The physical NAND page is programmed once. Commit signature, CRC, and transaction sequence echo are included in the initial page program.
8. V1 prohibits NAND erase/compaction during active acquisition. The pre-erased block reserve and safe-stop behavior require validation.
9. RTC invalidity, prescription expiry/revocation, critical faults, and incomplete recovery cannot be bypassed by BLE reconnect, USB activity, or a reboot.
10. Production authorization, prescription verification, firmware signing, anti-rollback, and at-rest encryption must use an approved security design; no guessed cryptographic protocol or shared secret.

## 4. Required host-side golden vectors

### Storage

- CRC-32/IEEE known vectors, including empty input and `123456789` (expected `0xCBF43926`).
- Serialize/deserialize a full 4,096-byte page with deterministic field values.
- Validate page geometry arithmetic: 84-byte header + 3,996-byte payload area + 16-byte trailer = 4,096 bytes; CRC covers header + full payload area + commit signature + sequence echo, excluding the CRC field.
- RAW24 encode/decode for positive, negative, zero, minimum and maximum signed 24-bit values.
- Reject malformed payload length, sample count/channel mismatch, bad CRC, bad commit signature, sequence echo mismatch, unsupported codec, and truncated page.
- Simulate reset at every program/readback/metadata boundary and enforce one-program-per-page behavior.

### BLE

- Serialize every payload in `HALTER_BLE_Wire_Schema_v0.1.json` field-by-field; test exact offsets, little-endian order, exact size, reserved-zero behavior, and invalid enum handling.
- Test live frame bounds at ATT MTU 64 and 247; test sample-index continuity and explicit gaps under dropped notifications.
- Test unknown major version, short/long payloads, command fragment timeout, conflicting fragment duplicates, duplicate request IDs, request-ID wrap, unauthorized role, and expired authorization.
- Test that a reconnect creates a new stream ID and no historical replay.

### USB

- Test 32-byte header CRC, payload CRC, exact frame lengths, arbitrary USB packet segmentation, and maximum frame size.
- Test interrupted export at every chunk boundary; verify resume identity, chunk order/offset, final SHA-256, and host-side durable write before chunk acknowledgement.
- Test conflicting sequence reuse, stale transfer ID, changed source archive, destination full, host crash, and disconnect.
- Assert that no failed/incomplete/unverified transfer can enable reclamation.

## 5. Implementation sequence and stop conditions

1. **Milestone 0:** inspect repository and report actual target/build environment before changing files.
2. **Milestone 1:** implement portable storage serialization, CRC, RAW24 conversion, and tests.
3. **Milestone 2:** implement NAND simulator, allocator/recovery model, and power-failure injection.
4. **Milestone 3:** integrate NAND hardware only after device count/topology and exact datasheet/revision are confirmed.
5. **Milestone 4:** integrate acquisition and storage worker with measured timing.
6. **Milestone 5:** lifecycle, metadata, capacity warning, and safe-stop behavior.
7. **Milestone 6:** BLE/USB host/device golden-vector integration.
8. **Milestone 7:** production security integration and release verification only after approved security formats/key custody are available.

Stop and report rather than guess if the repository target, board routing, NAND topology, ADS1293 wiring, or approved production-security contract is missing. Continue independent portable work where possible.

## 6. Evidence reporting template

For every milestone report:

- Files inspected and changed.
- Exact build/test commands and their exit status.
- Test counts and results (`PASS`, `FAIL`, `NOT RUN`).
- Hardware assumptions and hardware tests not performed.
- New issues, contract changes, and decision-register updates.
- Next smallest safe step.

A compile-only result is not evidence of NAND power-loss safety, clinical suitability, BLE throughput, USB throughput, battery runtime, or production security.
