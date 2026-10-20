# HALTER Project Instructions for Claude Code

## Project status

This is a **new firmware project**; no existing HALTER firmware exists. Follow `HALTER_WBS_v0.1.md` and `docs/development_plan.md`. WBS 0.1 (workspace) is complete. Work one package at a time and stop at each exit gate for review. Do not attempt to implement the whole product in one pass.

Hardware integration proceeds one interface at a time (for example NAND on SPI first, then the next interface, then ADS1293), each gated on its own hardware evidence and bench test record before the next begins.

## Source of truth

The reviewed starting snapshot is in `docs/baseline/` after setup. Read its `README.md`, product requirements, embedded SRS, interface contracts, decision register, firmware architecture, storage specification and verification plan, BLE ICD/schema, USB ICD, hardware feasibility report, implementation plan, open questions and readiness checklist before implementing behavior. `HALTER_WBS_v0.1.md` controls task order.

## Platform facts and unknowns

- Development intent: Pro Micro nRF52840 board; exact vendor/product/revision and schematic still require verification.
- Production/platform candidates: nRF52840 and Seeed XIAO nRF54LM20A are candidates to evaluate, not assumed drop-in compatible.
- Documented SDK baseline: NCS v3.2.2 / Zephyr 4.2.99, but use only after checking actual installed environment and compatibility.
- AFE: ADS1293.
- NAND candidate: Alliance AS5F38G04SND-08LIN, 8 Gbit. Exact fitted part/revision, device count and topology must be verified.
- Sampling target: 250 samples/second/channel; one-lead first, three-lead only after validation.
- 30-day retention is not a V1 hard limit. RAW24 is canonical V1 storage; lossless compression is future work and no ratio may be assumed.
- Exact board target, pin map, NAND topology, ADS1293 wiring, USB routing and battery behavior are not confirmed. Do not guess them.

## Safety and integrity rules

- Never fabricate samples or silently hide gaps.
- Never accept a record without format, signature, sequence, CRC and ECC validity checks.
- Never program a physical NAND page twice.
- Never assume an in-progress program/erase was cancelled after timeout.
- Never erase unexported or otherwise retained recordings.
- A successful copy or cloud upload alone does not authorize reclamation.
- BLE disconnect does not stop otherwise-safe local recording; reconnect does not resume a stopped recording.
- Keep production security, prescription verification and firmware signing designs explicit; do not invent cryptography or hardcoded secrets.
- Do not claim clinical validation or production readiness without evidence.

## Development workflow

- Execute one WBS work package at a time. Do not automatically continue past its exit gate.
- Before each package, state scope, proposed files, assumptions and tests. Afterward report exact files changed, build/test commands and results, and `PASS`, `FAIL`, or `BLOCKED`.
- Separate host tests, simulator tests, Zephyr builds and physical hardware tests. Mark unrun tests `NOT RUN`.
- Start with repository/environment setup and host-side portable serialization/CRC/RAW24/protocol tests. Physical integration is gated by hardware evidence.
- Ask before system-wide installations, destructive actions or changes to approved product decisions.
- Update decision register/open questions if implementation evidence exposes a real discrepancy. Do not silently change requirements.
- Do not commit credentials, private keys, patient data, SDK copies or build output.

## Confirmed V1 transport boundary

- BLE is for live ECG monitoring, status/events and authorized control only. Do not implement historical ECG download or replay over BLE.
- USB custom service protocol is the sole V1 path for bulk historical ECG export, conditional on verified hardware routing. Export is resumable and integrity-verified; reclamation is separate and authorized.

## Storage baseline

- Candidate page geometry is 4096 bytes; candidate fields must be validated with explicit byte layouts and golden vectors before freeze.
- RAW24 is the V1 canonical sample encoding. Keep storage codec IDs/versioning, lengths and RAW24 fallback so future lossless compression can be introduced without changing BLE/USB transport framing.
- NAND pages are programmed once. V1 prohibits erase/compaction during active acquisition and uses a verified pre-erased block reserve; safe-stop if reserve cannot be maintained.
- The one-page-equivalent loss budget, timing, power, capacity and throughput are requirements to validate, not guarantees.
