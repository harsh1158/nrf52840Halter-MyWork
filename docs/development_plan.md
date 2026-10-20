# HALTER Development Plan (working, v0.2)

Status: working plan layered on `HALTER_WBS_v0.1.md`, which remains the controlling baseline.
Nothing here changes an approved product decision. Deviations from WBS order are listed in section 3 and need reviewer approval.

## 1. Current state (2026-10-21)

- Repository holds documents only (`docs/baseline/`); no source tree, CMake project or tests yet.
- Present: cmake, ninja, gcc, Python 3.14.4. Missing/not found: west, arm-none-eabi-gcc, nrfutil, NCS/Zephyr.
- Unverified: board revision and pin map, NAND count/topology/revision, ADS1293 wiring, USB routing, battery behavior.

## 2. Tracks

- **Track A (portable, host-only):** starts now.
- **Track B (hardware/SDK):** gated on board, NAND, NCS evidence.
- **Track C (security):** gated on an approved production security design.

## 3. Changes from the baseline WBS order (proposed)

| # | Change | Reason |
|---|---|---|
| C1 | WBS 0.4 includes a mandatory contradiction check (see 4.0) before any layout code. | A layout error found after golden vectors exist is costly. |
| C2 | WBS 1.1 includes sanitizers, strict warnings, a fuzz/property harness and a one-command check script. | "Malformed data is never accepted" is a property; fuzzing tests it better than hand-written cases. |
| C3 | NAND simulator and recovery model (2.1-2.3) are done before BLE/USB vectors (1.5). | Highest-risk logic; it can force page-format changes. 1.5 is not on its critical path. |
| C4 | Wire constants are generated from a single source (BLE schema JSON; a storage layout table) with a test that checks against the prose ICDs. | Removes hand-copied byte offsets. |
| C5 | Add `docs/traceability.md` from 0.1 onward. | Avoids reconstructing requirement-to-test mapping at WBS 9.2. |
| C6 | Raise NCS install and board/NAND questions early (see 6). | Longest-lead items; they gate Track B. |

## 4. Track A sequence

### 4.0 WBS 0.1 - workspace
Skeleton: `src/`, `include/halter/`, `tests/host/`, `firmware/` (placeholder), `tools/`, `docs/`. README, `docs/baseline_manifest.md` (hashes), environment-audit template, `docs/traceability.md` stub, coding conventions (explicit error enums on every public API; no native struct casts; portable code free of Zephyr headers behind a thin platform layer). Gate: `git status` clean, no build output/secrets tracked.

### WBS 0.2 - environment audit
`docs/environment_audit.md` with exact versions and command list. No installs without approval.

### WBS 0.3 - hardware evidence register
`docs/hardware_evidence.md`, `docs/hardware_blockers.md`. Known vs unknown kept separate.

### WBS 0.4 - baseline manifest and contradiction check
Hash all baseline documents. Check at minimum:
- 3,924-byte transaction cap + 72-byte staging guard = 3,996-byte payload area.
- 84 + 3,996 + 16 = 4,096; CRC coverage and field exclusion in Storage Spec vs Checklist.
- BLE wire schema JSON vs BLE ICD prose (offsets, lengths, enums).
- USB 32-byte header and CRC fields vs USB ICD examples.
- Root-level duplicates vs `docs/baseline/` copies.
Findings go in a reviewed open-issues list; use the safer behavior and do not silently change decisions.

### WBS 1.1 - host skeleton
CMake project, portable library target, test target. `-Wall -Wextra -Werror`, ASan/UBSan build option, fuzz/property harness stub, `tools/check.sh` (configure, build, test). clang-format/cppcheck only if installed. Review stop after 1.1.

### WBS 1.2 - 1.4 - storage
1.2 serializer with explicit offsets and golden bytes (layout table as source, C4). 1.3 CRC-32/IEEE (`123456789` -> `0xCBF43926`) and RAW24 for 1 and 3 channels. 1.4 negative tests plus fuzzing of the page parser.

### WBS 2.1 - 2.3 - NAND model and recovery (moved ahead of 1.5, C3)
Simulator (program-once, block erase, bad blocks, ECC, timeouts, interruption), append-only allocator and recovery scan, power-fail injection at every program/verify/metadata boundary. Loss budget marked pending physical validation.

### WBS 1.5 - protocol golden vectors
BLE constants generated from the schema JSON; USB framing, segmentation, resume. Prose-vs-schema consistency test (C4). Discrepancies recorded before integration.

## 5. Tracks B and C (unchanged from WBS)

- B: 3.1, 3.2, 4.1, 4.2, 5.1, 5.2, 7.2 (USB only if routing verified). Start only when the relevant evidence exists.
- C: 8.1 then 8.2, only after an approved security design.
- 6.1, 6.2, 7.1, 9.1, 9.2, F.1, F.2 follow the baseline order and dependencies.

## 6. Open requests to the project owner

1. Exact Pro Micro nRF52840 vendor/revision and schematic or pinout (OQ-001).
2. NAND device count, part and revision (OQ-002, OQ-003).
3. Permission to install NCS v3.2.2 (asked before any install) so `jedec,spi-nand` support can be audited (OQ-004).
4. Expected bench-access date for board and AFE.
5. Security owner for WBS 8.1.

## 7. Reporting per package

Scope, files, assumptions, tests before; files changed, exact commands and results, PASS/FAIL/BLOCKED, tests not run, next step after. One package at a time; stop at each exit gate.
