# HALTER USB Interface Control Document (ICD)

**Document ID:** HALTER-USB-ICD-001  
**Version:** 0.1  
**Status:** Draft engineering baseline; hardware/security validation required  
**Date:** 2026-10-19

## 1. Purpose and scope

USB is the sole V1 interface for bulk historical ECG export. The firmware exposes a vendor-specific USB Full-Speed interface on the nRF52840, subject to confirmation that the actual board/PCB routes native USB correctly. Export is allowed only while acquisition is stopped. The laptop utility is intended for Windows, Linux, and macOS.

This protocol defines framing, bounded transfer, resumption, and integrity behavior. It does **not** finalize production authentication cryptography, archive encryption, USB descriptor implementation, or host driver binding. Do not invent these security details in firmware.

## 2. USB transport baseline

- USB Full-Speed bulk endpoints, maximum packet size 64 bytes. Endpoint packet boundaries are transport details and must not be treated as HALTER frame boundaries.
- One active export transfer per device.
- Device remains in a stopped/non-acquiring state for the entire historical export session. If acquisition becomes required, abort export cleanly before starting acquisition; do not run both concurrently in V1.
- Use bounded endpoint queues and a single USB protocol worker. USB work must never block the acquisition ISR or storage worker when acquisition is stopped; normal recording is not active during export.
- Windows host target: WinUSB-compatible vendor interface if supported by the chosen USB stack and Microsoft OS descriptors. Linux/macOS: libusb-compatible host backend. Validate driver binding and permissions on each OS; no claim of zero-driver setup until tested.

## 3. Frame format

Every HALTER protocol frame has a 32-byte header, payload, and 4-byte payload CRC trailer. All multibyte integers are little-endian. Do not cast native C structures onto the wire.

| Offset | Size | Field | Meaning |
|---:|---:|---|---|
| 0 | 4 | `magic` | ASCII `HLTR` (`48 4C 54 52`) |
| 4 | 1 | `protocol_major` | 1 |
| 5 | 1 | `protocol_minor` | 0 |
| 6 | 1 | `frame_type` | Message type from section 4 |
| 7 | 1 | `flags` | Reserved zero in v1 |
| 8 | 8 | `transfer_id` | Opaque transfer identifier; zero for discovery/auth bootstrap |
| 16 | 4 | `sequence` | Request or data-frame sequence, scoped to transfer |
| 20 | 4 | `payload_length` | Number of payload bytes, not including header/trailer |
| 24 | 2 | `status_code` | Response status; zero in requests unless defined otherwise |
| 26 | 2 | `reserved` | Must be zero |
| 28 | 4 | `header_crc32` | CRC-32/IEEE over bytes 0..27 |
| 32 | N | `payload` | Bounded payload |
| 32+N | 4 | `payload_crc32` | CRC-32/IEEE over payload only; empty payload CRC follows standard CRC-32/IEEE empty-input result |

Export-data payloads are at most 4,114 bytes (18 bytes of chunk metadata plus 4,096 data bytes); control payloads are at most 1,024 bytes. A complete protocol frame is therefore at most 4,150 bytes. The 4,096-byte value is the archive data chunk size, not the complete frame payload size. Reject unknown major versions, nonzero reserved fields, bad header CRC, length overrun, invalid frame types, and bad payload CRC. A framing error must not change recording, archive, or reclamation state.

CRC-32/IEEE parameters: reflected polynomial `0xEDB88320`, initial `0xFFFFFFFF`, final XOR `0xFFFFFFFF`. CRC detects accidental corruption only; it is not authentication.

## 4. V1 frame types

| Value | Name | Direction | Purpose |
|---:|---|---|---|
| `0x01` | `HELLO` | Host → device | Protocol/version discovery |
| `0x02` | `GET_DEVICE_INFO` | Host → device | Read public device/protocol information |
| `0x03` | `AUTH_BEGIN` | Host → device | Begin approved device/host authorization flow; payload schema OPEN |
| `0x04` | `AUTH_RESPONSE` | Host → device | Continue approved authorization flow; payload schema OPEN |
| `0x05` | `LIST_RECORDINGS` | Host → device | Enumerate exportable sessions/segments using bounded pagination |
| `0x06` | `BEGIN_EXPORT` | Host → device | Request export of a specific stable session/archive identity |
| `0x07` | `READ_EXPORT_CHUNK` | Host → device | Request a specific chunk index/offset |
| `0x08` | `EXPORT_DATA` | Device → host | Return archive bytes and chunk metadata |
| `0x09` | `ACK_VERIFIED_CHUNK` | Host → device | Acknowledge destination write and local chunk verification |
| `0x0A` | `GET_TRANSFER_STATUS` | Host → device | Read transfer identity, next eligible chunk, and completion state |
| `0x0B` | `FINALIZE_EXPORT` | Host → device | Ask device to confirm transfer/archive identity and final digest |
| `0x0C` | `CANCEL_TRANSFER` | Host → device | Cancel transfer without modifying source data |
| `0x0D` | `AUTHORIZE_RECLAMATION` | Host → device | Separate explicit, authenticated/audited request for a specific verified archive; disabled until production authorization design is approved |
| `0x0E` | `GET_EVENT_HISTORY` | Host → device | Read bounded audit/event pages |
| `0x7F` | `ERROR` | Either direction | Stable error code and bounded diagnostic context without secrets |

All commands receive a response correlated by `sequence` and `transfer_id`. Retries must be idempotent. If a request sequence is repeated with identical content, return the prior result or current operation state; if repeated with different content, reject it. Persistent operations require durable idempotency beyond a volatile USB connection.

## 5. Export archive stream and chunking

- Canonical archive is a versioned deterministic binary stream, beginning with a fixed archive header and manifest and followed by the selected session's validated transaction data and gap/event metadata. The exact archive field schema is a separate versioned artifact and must preserve device/pseudonymous assignment/session/segment IDs, lead configuration, sample rate, sample/time anchors, gap boundaries, integrity metadata, and format version.
- `BEGIN_EXPORT` returns a stable `archive_id`, `transfer_id`, total archive byte length if known, chunk size (4,096 bytes), archive format version, and expected SHA-256 digest. If total length/digest cannot be computed before transfer, the device must explicitly return an “unknown until finalized” flag; it must not invent values. Prefer computing the manifest/digest before export begins.
- Chunk indexes start at zero. Chunk offset is `chunk_index * 4096`; the last chunk may be shorter. Every `EXPORT_DATA` payload carries the chunk index (u32), archive offset (u64), data length (u16), chunk CRC-32/IEEE (u32), then data bytes. The data length is at most 4,096 bytes. The outer frame payload CRC is also checked.
- Host writes each chunk to a temporary/incomplete archive, flushes it to durable storage, verifies chunk CRC and expected offset/index, then sends `ACK_VERIFIED_CHUNK`. A chunk ACK is not proof of complete archive verification and never authorizes source reclamation.
- On reconnect, the host presents `archive_id`, `transfer_id`, and its highest contiguous durably verified chunk index. The device validates that the source archive identity still matches and returns the next expected chunk. The host independently revalidates its local resume metadata and file length; if inconsistent, restart to a new temporary file rather than skipping bytes.
- After all chunks, the host computes SHA-256 over the exact canonical archive bytes and compares it with the device-provided expected digest. `FINALIZE_EXPORT` confirms the device's stable archive identity and digest. Only after both sides agree is the destination marked verified. Preserve incomplete archives as temporary/unverified; never silently promote them.
- The host records operator identity, destination, device/archive IDs, digest, verification result, time, and software version in the export audit record.

## 6. Reclamation safety

Successful export and reclamation are separate transactions. Reclamation is permitted only when the specific archive is completely verified, the operator is authenticated and authorized, retention policy permits it, the host confirms the exact archive identity, and the device durably records the authorization/audit event. V1 `AUTHORIZE_RECLAMATION` remains disabled until production authentication and authorization claims are approved. USB disconnect, host crash, CRC success, cloud upload, or a chunk ACK never authorize deletion.

## 7. Error codes

| Code | Name | Handling |
|---:|---|---|
| `0x0000` | `OK` | Operation succeeded |
| `0x0001` | `ACCEPTED` | Accepted for processing; query status |
| `0x0100` | `ERR_BAD_MAGIC` | Reject frame |
| `0x0101` | `ERR_BAD_HEADER_CRC` | Reject frame |
| `0x0102` | `ERR_BAD_PAYLOAD_CRC` | Reject frame; retry chunk if applicable |
| `0x0103` | `ERR_BAD_LENGTH` | Reject frame |
| `0x0104` | `ERR_UNSUPPORTED_VERSION` | Reject without changing state |
| `0x0105` | `ERR_UNKNOWN_FRAME_TYPE` | Reject |
| `0x0200` | `ERR_NOT_AUTHENTICATED` | Require approved auth flow |
| `0x0201` | `ERR_NOT_AUTHORIZED` | Deny operation |
| `0x0300` | `ERR_ACQUISITION_ACTIVE` | Export unavailable until stopped |
| `0x0301` | `ERR_UNKNOWN_ARCHIVE` | Refresh catalog |
| `0x0302` | `ERR_ARCHIVE_CHANGED` | Abort; retain destination as unverified |
| `0x0303` | `ERR_INVALID_OFFSET` | Reject chunk request |
| `0x0304` | `ERR_TRANSFER_MISMATCH` | Re-establish transfer |
| `0x0305` | `ERR_RECLAMATION_DISABLED` | V1 production security gate not met |
| `0x0400` | `ERR_BUSY` | Retry after status query/backoff |
| `0x0401` | `ERR_TIMEOUT` | Retry idempotently |
| `0x0500` | `ERR_INTERNAL` | Stop operation safely; preserve source |

## 8. Authentication and privacy boundary

Device-side authentication and authorization are required for protected export and all destructive actions. Local laptop login alone is insufficient. The actual challenge-response, cryptographic algorithms, key custody, device credential provisioning, revocation, offline use, and archive encryption envelope must be defined by the approved production security design. Until then, implement interfaces and test-only mocks; do not ship a guessed protocol or shared secret.

Do not include patient names in USB discovery responses or logs unless explicitly required and approved. Use stable opaque IDs and pseudonymous assignment identifiers. Do not log credentials, keys, or challenge secrets.

## 9. Verification plan

- Golden vectors for header fields, CRC-32/IEEE, maximum/minimum frames, and endianness.
- Reject bad magic/header CRC/payload CRC/reserved bits/lengths/versions.
- Host/device framing over arbitrary 64-byte USB packet boundaries.
- Interrupted transfer at every chunk boundary; reconnect and resume with valid and invalid host metadata.
- Duplicate, reordered, stale, and conflicting ACKs/requests.
- Destination full, process crash, disconnect, corrupt chunk, digest mismatch, and changed source identity.
- Verify no reclamation follows incomplete transfer, CRC-only success, unauthorized operator, stale transfer, or USB disconnect.
- Verify acquisition-active export is rejected; USB routing, descriptors, host binding, throughput, and power must be tested on actual hardware.
