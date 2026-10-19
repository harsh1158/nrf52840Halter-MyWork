# HALTER Claude Development Handoff v0.8

**Status:** Controlled engineering baseline for staged implementation. This package is not evidence of clinical validation, production security approval, or physical-hardware verification.

## Start here — repository does not exist yet

1. Create a new empty `HALTER` project folder and open it in Claude Code.
2. Follow `HALTER_New_Project_Setup_Guide_v0.1.md` to place the baseline documents under `docs/baseline/`.
3. Paste `CLAUDE_FIRST_PROMPT.md` and ask Claude to execute **WBS 0.1 only**. Stop for review at the exit gate.
4. Continue through `HALTER_WBS_v0.1.md` one work package at a time.
5. Do not begin hardware-specific coding before the exact board, pin map, NAND topology and USB routing are evidenced.
6. Treat storage and wire formats as candidate contracts until golden-vector and fault-injection tests pass.

## Included documents

- `HALTER_Product_Requirements.md` — product-level requirements.
- `HALTER_Embedded_SRS.md` — embedded firmware requirements.
- `HALTER_Android_SRS.md` — Android V1 requirements; no historical ECG download over BLE.
- `HALTER_Interface_Contracts.md` — cross-subsystem invariants.
- `HALTER_Architecture_Decision_Register_v0.5.md` — decisions A1–A219 and supersessions.
- `HALTER_Firmware_Architecture_v0.2.md` — module boundaries and lifecycle rules.
- `HALTER_Storage_Format_Spec_v0.4.md` — candidate 4,096-byte NAND page format and recovery rules.
- `HALTER_Storage_Verification_Plan_v0.1.md` — storage test strategy.
- `HALTER_Future_Work_Register_v0.1.md` — future lossless-compression and retention evaluation.
- `HALTER_BLE_Interface_Control_Document_v0.2.md` — GATT contract and behavior.
- `HALTER_BLE_Wire_Schema_v0.1.json` — machine-readable BLE field layouts and command payloads.
- `HALTER_USB_Interface_Control_Document_v0.1.md` — custom USB export protocol.
- `HALTER_Hardware_Feasibility_Report_v0.2.md` — current hardware/capacity findings.
- `HALTER_Implementation_Plan_v0.3.md` — staged development plan.
- `HALTER_Implementation_Readiness_Checklist_v0.1.md` — consistency, tests, and implementation gates.
- `HALTER_Open_Questions.md` — active validation and decision register.
- `CLAUDE.md` and `CLAUDE_START_HERE.md` — Claude Code working instructions.

## Confirmed product/architecture boundaries

- BLE V1 supports live ECG, status, events, and authorized control. No historical ECG replay/export over BLE.
- USB V1 is the only bulk historical ECG export path, using a custom protocol. Export requires acquisition stopped, is resumable, and must be integrity-verified. Reclamation is a separate authorized/audited action and remains disabled until production security is approved.
- Local NAND is authoritative; do not overwrite unexported recordings.
- RAW24 remains the canonical V1 stored sample representation at the 250 SPS/channel target. Thirty-day retention is a future objective, not a V1 hard requirement. Lossless compression is a future measured optimization; no ratio is assumed.
- NAND pages are programmed once. Commit metadata is included in the initial page program. V1 prohibits erase/compaction during active acquisition and uses a verified pre-erased block reserve.
- The one-page-equivalent data-loss budget, timing, power, capacity, and throughput are requirements to validate, not guarantees.
- Exact board/pin map, NAND device count/topology, fitted NAND revision, ADS1293 wiring, native USB routing, and battery behavior must be established from source/BOM/schematic and hardware. Do not guess.

## Current handoff status

Portable storage-format and protocol serialization work can begin after a repository/toolchain audit. Physical integration remains gated by the board/BOM/schematic audit. Production authentication, prescription-signature verification, firmware signing/anti-rollback implementation, and at-rest encryption require an approved production security design; do not ship guessed cryptography or shared secrets.


## New in v0.8

- `HALTER_WBS_v0.1.md` — stepwise work breakdown structure with dependencies and exit gates.
- `HALTER_New_Project_Setup_Guide_v0.1.md` — how to create the new repository and provide context to Claude Code.
- `CLAUDE_FIRST_PROMPT.md` — ready-to-paste first prompt, scoped to WBS 0.1 only.
- `CLAUDE.md` and `CLAUDE_START_HERE.md` now explicitly assume a new repository rather than an existing firmware tree.
