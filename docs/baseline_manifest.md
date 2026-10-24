# Baseline Manifest

Snapshot of `docs/baseline/` taken at WBS 0.1 (2026-10-21). Handoff package self-identifies as v0.8 (`docs/baseline/README.md`). SHA-256 values are of the files as committed. Contradiction check is WBS 0.4 and is **not yet done**.

| File | SHA-256 |
|---|---|
| CLAUDE_FIRST_PROMPT.md | `0711b4916b1aa3ac96ea46f60b8f4fc3c189393c45bcca312908ae7935480958` |
| CLAUDE.md | `38766a20db2138cef73ce0fd484c00ff774a7232a8d21108ac93b6a0f8ed093f` |
| CLAUDE_START_HERE.md | `5fdbe6a4e53b88157f863b75b0ccc4121f02332e97e7e286a2bbf451304cf5eb` |
| HALTER_Android_SRS.md | `6e0c895b95474fa2df981c5984e8ec75841204cdd6a09b2f30f8977e368b6ad0` |
| HALTER_Architecture_Decision_Register_v0.5.md | `a6c2e2603722ae6ab64c9a2010091512454dc0e5f475e0aa7a19dd95867aa293` |
| HALTER_BLE_Interface_Control_Document_v0.2.md | `09ab368f91020a68d9938876278c8f4ad56517ef783ac93c6ab6f313df60edf8` |
| HALTER_BLE_Wire_Schema_v0.1.json | `31bfae71b1023fbef8a30b282b293b9f413532dc66f1b4237ca92778182419e8` |
| HALTER_Embedded_SRS.md | `06406f7e971bf9fa9899e145adcd8c0bddd1bf1f0ac01cb169d0283395a146da` |
| HALTER_Firmware_Architecture_v0.2.md | `d5a10522f1a1181a900f7a9298427be62a18382f574d59f452a769ce14afa102` |
| HALTER_Future_Work_Register_v0.1.md | `18f3a7dc9d46ee4757e1400cc4c3d00c46a5be83fcc0ba99da2142a701ace4bc` |
| HALTER_Hardware_Feasibility_Report_v0.2.md | `198495ed948733bcfe7b4abf873a70cb5941f855fcc6c36342560381344e4cab` |
| HALTER_Implementation_Plan_v0.3.md | `a943a3d1adf019e0c4fe1d0e00e2cc272e4415b5b2f75af202d7fd2343983bfc` |
| HALTER_Implementation_Readiness_Checklist_v0.1.md | `c71c086c492781185dae4e370706647e662c5372df1cb810c5b0f122e9781c5b` |
| HALTER_Interface_Contracts.md | `722893f950fd95351055c61b473898bd6cf64d51da13bac98a71e6c86ef476cc` |
| HALTER_New_Project_Setup_Guide_v0.1.md | `637a42c240269880b7393831866026284b536e4e14bd85b6429a75b5278b66dc` |
| HALTER_Open_Questions.md | `59e4c6bddc614601c4ad938c2a5af87bbb04157d23857a75455a4f758a3adf84` |
| HALTER_Product_Requirements.md | `52a6b32d1a5ab5bf5e9d4ed4d5d99001e2a708620aa355a33157012b5bf14236` |
| HALTER_Storage_Format_Spec_v0.4.md | `d04f6bce97963bb543ec1972941076c2cec747f407b1244340ae14d077f1b9a7` |
| HALTER_Storage_Verification_Plan_v0.1.md | `c832d665c36c25ec4fdf1fb9638def6eacca1e1e73e78c964eb5994b52613e46` |
| HALTER_USB_Interface_Control_Document_v0.1.md | `2f57640968e658bcc2f065d8822b81f74681ff942388270d0bae383a27e2704e` |
| HALTER_WBS_v0.1.md | `fd21283995970f4d294be0951c02bc105b61a6ac1363dfd4161ef7b4f5cb8920` |
| README.md | `08c3ff2d93c231d71f9a1bd5a5b518221db9bc269260f118a9cc1c7091d94167` |

## Notes

- Root copies of `CLAUDE.md`, `CLAUDE_FIRST_PROMPT.md`, `CLAUDE_START_HERE.md`, `HALTER_New_Project_Setup_Guide_v0.1.md` and `HALTER_WBS_v0.1.md` are byte-identical to the baseline copies at this snapshot.
- Root `README.md` is project-specific and intentionally differs from `docs/baseline/README.md`.

## WBS 0.4 contradiction check (2026-10-22)

Scope: Storage Format Spec v0.4, Storage Verification Plan v0.1, Decision Register v0.5 (A126/A128/A202-A218), Firmware Architecture v0.2, Feasibility Report v0.2, Readiness Checklist v0.1, BLE ICD v0.2 and Wire Schema v0.1, USB ICD v0.1, Product Requirements, Android SRS. Method: manual reading plus scripted checks of the BLE schema (field contiguity, declared sizes, enum references). Baseline files were not edited.

Classification: **C** = contradiction between documents, **G** = gap (value needed for implementation is undefined), **N** = note.

### Storage page (blocks WBS 1.2)

Arithmetic verified, consistent across all documents:
- Header fields sum to 84 bytes; offsets 0 / 84 / 4080 / 4084 / 4088; total 4,096.
- CRC input = header (84) + payload area (3,996) + commit signature (4) + sequence echo (8) = 4,092 bytes. The CRC field (4084..4087) sits between signature and echo, so CRC input is two ranges: [0, 4084) and [4088, 4096).
- 3,924 = 1,308 one-channel samples x 3 = 436 three-channel frames x 9. 3,924 + 72 = 3,996.
- CRC-32/IEEE parameters identical in Storage Spec and USB ICD.

| ID | Type | Finding | Proposed resolution (needs approval) |
|---|---|---|---|
| S-1 | G | Header `magic` value not defined. | ASCII `HLPG` (`48 4C 50 47`), distinct from USB frame magic `HLTR`. |
| S-2 | G | Commit signature value not defined. | Fixed 4-byte constant ASCII `HCMT` (`48 43 4D 54`); never 0x00000000 or 0xFFFFFFFF. |
| S-3 | G | `format_version` value not defined. | `0x0001`; `header_size` must equal 84. |
| S-4 | G | `record_type` values not defined. | `0x01` = ECG transaction; all others reserved/rejected until metadata records are specified. |
| S-5 | G | `lead_mode` values not defined for storage. | Reuse BLE `LeadMode` enum: 1 = ONE_LEAD (1 channel), 2 = THREE_LEAD (3 channels); 0 rejected in a stored record. |
| S-6 | G | Encoding/codec ID registry required by spec section 13 (A218) but not given. | `0x01` = RAW24 (same value as BLE `sample_format`); 0 and unknown IDs rejected. |
| S-7 | G | `flags` bits not defined. | All bits reserved zero in v1; non-zero rejected. |
| S-8 | G | Content of payload-area bytes beyond `payload_length` defined only for the full-page case ("remaining 72 bytes"). A short final transaction leaves more than 72 unused bytes. | All payload-area bytes from `payload_length` to 3,995 are 0xFF and are checked on read; mismatch rejects the page. |
| S-9 | G | `timebase epoch` (4 bytes) meaning not defined. | Counter identifying the monotonic tick domain; increments whenever the tick base restarts (for example each boot). Serializer treats it as opaque u32 until lifecycle work defines it. |
| S-10 | N | Validity rules implied but not listed together. | Accept only if: magic, version, header_size, record_type, flags, lead_mode, encoding valid; 0 < sample_count; payload_length <= 3,924; RAW24 payload_length == sample_count x channels x 3; padding 0xFF; signature; echo == header sequence; CRC. ECC handled by the driver layer. |
| S-11 | N | Storage Spec has two sections numbered 13. | Editorial only. |

No contradiction found. S-1 to S-9 must be fixed (as candidate values) before golden vectors in WBS 1.2.

### BLE (affects WBS 1.5, not 1.2)

Schema check: command header 10, result header 12, capabilities 20, device_status 72, time_anchor 28, event 60 + variable, live ECG 23 + variable. All fields contiguous, sizes match declarations. All 22 command names in the schema match the ICD opcode registry.

| ID | Type | Finding |
|---|---|---|
| B-1 | C | Fragment envelope byte 0 (fragment version = 1) and command header byte 0 (`protocol_major` = 1) are identical; both are written to Command RX, so a receiver cannot tell a fragment from an unfragmented command. Needs a protocol decision (for example a distinct first-byte value, or always using the envelope). Fragment envelope also absent from the JSON schema. |
| B-2 | C | Live ECG payload order is described as "sample-major, then channel-major" (ICD) and "sample-major, channel-major" (schema), which is self-contradictory. Storage spec says three-channel frames are interleaved. Proposed: interleaved by sample frame (s0c0 s0c1 s0c2 s1c0 ...). |
| B-3 | G | `SET_TIME.time_source` references enum `TimeSource`, which is not in `enum_baseline`. |
| B-4 | G | `device_status` (72 bytes) and `event` (60 + data) do not fit in one notification at the 64-byte minimum MTU (61-byte value). Reads can use long read; notifications cannot. Needs a rule (minimum MTU for status/event notifications, or a compact form). |
| B-5 | G | `event.total_length` is u8, so header + `event_data` is capped at 255 bytes (event data <= 195), while `event_data_length` is u16. Needs the bound stated. |
| B-6 | N | ICD section 7 says the time sub-second field is "microseconds or an explicitly specified fractional field"; schema and ICD 15.7 use nanoseconds. Schema governs per ICD 15.1. |
| B-7 | N | ICD says `GET_EVENT_HISTORY` paging payload is TBD; schema defines a 6-byte payload. Schema governs. |
| B-8 | N | Opcode values and result codes exist only in the ICD prose, not the JSON schema. Generated constants (plan C4) will combine both sources and test them against each other. |
| B-9 | N | `FACTORY_TOOL` role exists in the ICD but not in schema `command_roles`. |

### USB (affects WBS 1.5 and 7.2)

Arithmetic verified: header 32 bytes; chunk metadata 4+8+2+4 = 18; max frame 32 + 4,114 + 4 = 4,150.

| ID | Type | Finding |
|---|---|---|
| U-1 | G | Response frames are not defined: no response frame types (other than `EXPORT_DATA` and `ERROR`) and no rule for when to use `ERROR` vs a non-zero `status_code` in a response with the request's frame type. |
| U-2 | G | Payload layouts for HELLO, GET_DEVICE_INFO, LIST_RECORDINGS, BEGIN_EXPORT, READ_EXPORT_CHUNK, ACK_VERIFIED_CHUNK, GET_TRANSFER_STATUS, FINALIZE_EXPORT, CANCEL_TRANSFER and GET_EVENT_HISTORY are not defined. Only the frame header and EXPORT_DATA metadata can be golden-tested now. |
| U-3 | G | Export archive format is a separate artifact that does not exist yet. |
| U-4 | N | BLE and USB result codes reuse numeric values with different meanings (e.g. 0x0100). Keep separate enums. |

### Decision register and requirements

No contradictions found. A212 (30-day gate) is explicitly superseded by A218; A214 (BLE live only, USB export) and A217 (no erase during acquisition) are consistent with all ICDs, SRS and Android SRS.

### Evidence that has changed since the baseline

- OQ-002: one NAND device fitted (owner, 2026-10-21). Single-device capacity figures apply.
- OQ-001: board is nice!nano-compatible, target `promicro_nrf52840/nrf52840/uf2` (owner, 2026-10-22).
- OQ-004: no `jedec,spi-nand` in NCS v3.2.2; project-local driver (A206) applies.
These are recorded in `docs/hardware_evidence.md`; the baseline Open Questions file is not edited.

### Exit gate

No unresolved contradiction in the first portable milestone's record layout (storage page): **PASS**, conditional on approval of candidate values S-1 to S-9 before WBS 1.2 golden vectors. B-1, B-2 and U-1 are real protocol issues to resolve before WBS 1.5.

### Addendum (2026-10-22)

| ID | Type | Finding |
|---|---|---|
| R-1 | C | Embedded SRS EMB-BLE-003 to 005 describe stored-recording transfer and resume under "BLE and command security". A214 (confirmed) makes USB the sole historical-export path. The SRS revision note says the newer decision register governs, so these are read as applying to USB export. |

Draft specifications closing S-1..S-9, B-1..B-5 and U-1..U-3 are in `docs/specs/` (NAND Layout v0.5, BLE ICD v0.3, USB ICD v0.2). They are candidates for review, not baseline.

### Owner decisions changing the baseline (2026-10-23)

Recorded in `docs/specs/HALTER_NAND_Layout_v0.6_draft.md` section 10 (D-1 to D-8). They change Storage Spec v0.4 sections 4, 7 and 10 and decisions A202/A207: compact 32-byte page header and 8-byte trailer, hardware-counted missed samples (per-page count plus gap events), 2-byte page sequence, metadata moved to MCU internal flash, events embedded in ECG pages plus a 4-block event ring. Baseline files are not edited; the decision register should be updated when the draft is approved.

### New discrepancy found in WBS 5.1 (2026-10-24)

| ID | Type | Finding |
|---|---|---|
| A-1 | C | **250 SPS is not achievable with the ADS1293 and its 4.096 MHz crystal.** ECG output rate = fS / (R1 x R2 x R3), fS 102.4 or 204.8 kHz, R1 in {2, 4}, R2 in {4, 5, 6, 8}, R3 in {4, 6, 8, 12, 16, 32, 64, 128} (TI SNAS602C eq. 5, Figures 63-64). Nearest rates: 200, 266.67 (period exactly 3.75 ms), 320 SPS. Exact 250 SPS would need a 3.840 MHz crystal (datasheet allows 3.7-4.5 MHz, with rates and bandwidths scaling). The baseline requirement (250 SPS/channel), the NAND page timestamp rule (frame k = epoch + k x 4 ms), BLE `sample_rate_hz` (u16, integer) and capacity figures all assume 250. Owner/product decision required; not changed silently. |

**A-1 resolution (owner, 2026-10-24): option A.** ECG output rate **266.67 SPS** (fS 102.4 kHz, R1 = 4, R2 = 6, R3 = 16; sample period exactly 3.75 ms; ADCMAX 0xF30000; filter bandwidth about 55 Hz per TI Table 8). The rate is carried in the data as a sample period (ns), so a later change (for example a 3.840 MHz crystal for exact 250 SPS) needs no format change. The baseline "250 SPS" requirement text is not edited; this is recorded as decision D-9 in the NAND layout draft. Clinical suitability of 266.67 SPS / 55 Hz bandwidth is an owner/clinical decision, not an engineering claim.
