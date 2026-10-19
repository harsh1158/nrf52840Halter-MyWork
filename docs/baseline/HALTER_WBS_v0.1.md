# HALTER Firmware Work Breakdown Structure (WBS)

**Version:** 0.1  
**Status:** Stepwise execution baseline for a new repository  
**Purpose:** Build HALTER incrementally with Claude Code; each work package has reviewable outputs and an exit gate.  

## Rules of execution

1. Work on **one work package at a time**. Do not implement the whole product in one prompt.
2. Before coding, show the proposed files, scope, assumptions, and tests for that package. Then implement only that package.
3. After coding, run the tests/builds available and report exact commands/results. Label physical tests `NOT RUN` until performed on hardware.
4. Keep a clean Git commit at each accepted package. Do not commit secrets, keys, patient data, or generated build trees.
5. Do not guess board targets, pin mappings, number of NANDs, USB routing, clinical limits, or production cryptography.
6. Requirements/ICDs are the baseline, but candidate storage layouts and wire schemas must pass golden-vector tests before they are frozen.
7. Do not proceed past a failed exit gate. Report the smallest blocker and a proposed resolution.

## Work packages and gates

| WBS | Work package | Main activities | Deliverables | Exit gate / dependency |
|---|---|---|---|---|
| 0.1 | Workspace and source control | Create project directory, initialize Git, add `.gitignore`, directory skeleton, README and coding conventions. | Clean initial repository and commit. | No secrets/build artifacts tracked; `git status` clean. |
| 0.2 | Environment audit | Inspect Ubuntu, installed west/CMake/Ninja/Python/compiler/Zephyr tooling; determine whether NCS v3.2.2 is installed and its exact version. Do not install/upgrade blindly. | `docs/environment_audit.md`, reproducible command list. | Actual versions and gaps documented; no unsupported board target assumed. |
| 0.3 | Hardware evidence register | Record available development board, exact product/link/revision, schematic, pin map, ADS1293 board, NAND part/revision/count, USB wiring and power source. | `docs/hardware_evidence.md`, `docs/hardware_blockers.md`. | Known facts separated from unknowns. Firmware portable work may continue while physical integration remains gated. |
| 0.4 | Architecture/contract baseline | Copy controlled HALTER requirements and ICDs into repository; identify version and hash; reconcile contradictions without silently changing decisions. | `docs/baseline_manifest.md`, reviewed open-issues list. | No unresolved contradiction in the first portable milestone's record layout. |
| 1.1 | Host-buildable project skeleton | Establish a portable C library/test target independent of Zephyr; add formatting/static-analysis hooks only if available. | CMake project, `src/`, `include/`, `tests/`, `docs/`. | Clean host configure/build/test from documented commands. |
| 1.2 | Storage record constants and serializer | Define named constants and explicit byte offsets for candidate 4096-byte page. No native struct casts or implicit padding. | Serializer/deserializer and format document updates if needed. | Golden byte vectors match exactly; all bounds checked. |
| 1.3 | CRC and RAW24 helpers | Implement CRC-32/IEEE with known vectors; encode/decode signed 24-bit little-endian samples for 1/3 channels. | Portable CRC/RAW24 library and tests. | Standard CRC vector passes; edge values and sign extension pass. |
| 1.4 | Storage negative tests | Cover truncated input, bad signature, unsupported version/codec, bad lengths, CRC mismatch, invalid sample/channel counts and sequence mismatch. | Unit-test suite and results. | All tests pass; malformed data never becomes accepted data. |
| 1.5 | Protocol golden vectors | Build host-side BLE and USB serializers/parsers from ICD/schema; validate UUIDs, field offsets, lengths and error behavior. | Golden vectors, schema validation tests. | Wire layouts and document examples agree; discrepancies are recorded before integration. |
| 2.1 | NAND behavior model | Create a host simulator for page-program-once, block erase, bad blocks, ECC outcomes, operation timeouts and interrupted operations. | NAND model and deterministic tests. | Simulator enforces NAND constraints; no hardware claims. |
| 2.2 | Allocation and recovery model | Implement append-only allocator, transaction IDs, recovery scan, commit validation and duplicate handling in portable logic. | Recovery module, fault-injection tests. | Interrupted operations never cause invalid data acceptance or retained-data deletion. |
| 2.3 | Power-fail campaign | Inject resets at each modeled program/verify/metadata boundary; verify the stated loss budget and recovery behavior. | Fault-injection report. | All model tests pass; target loss budget is explicitly marked pending physical validation. |
| 3.1 | Zephyr/NCS app scaffold | After environment audit, create a minimal Zephyr application for the verified development target and lock SDK/toolchain instructions. | `firmware/`, `west.yml` if appropriate, build instructions. | Clean build for exact verified board target. If target cannot be identified, remain blocked and do not guess. |
| 3.2 | Board/peripheral feasibility | Verify pin mux, SPI instances, chip selects, ADS1293 DRDY, NAND bus, power controls and native USB from schematic/board evidence. | Pin/peripheral matrix and approved devicetree overlay. | Every enabled peripheral maps to verified hardware. |
| 4.1 | Physical NAND driver | Implement or adapt SPI NAND support based on audited NCS version; reset/ID/parameter page/status/read/program/erase/ECC/bad-block handling. | Driver, Kconfig/devicetree, hardware test record. | Repeated bench read/program/verify/erase tests pass; no page programmed twice. |
| 4.2 | Storage worker and pre-erased pool | Single writer owns mutations; implement bounded queues, verified pre-erased blocks and safe-stop on reserve depletion. | Storage service and queue/timeout tests. | Acquisition never waits for storage; timing/loss budget measured on target. |
| 5.1 | ADS1293 bring-up | Verify register configuration, DRDY timing, channel mapping, lead-off behavior and sample conversion using actual schematic/datasheet. | AFE driver, register tests, bench evidence. | 250 SPS timing and data integrity verified on hardware; no fabricated samples. |
| 5.2 | Acquisition pipeline | Timestamp samples with monotonic clock/sample index; decouple acquisition, storage and BLE; explicit gap markers. | Acquisition module and timing tests. | No unexplained gaps under tested load; hardware test evidence retained. |
| 6.1 | Lifecycle and metadata | Assignment/session state, manifests, event journal, RTC validity, recovery and cause-dependent resume rules. | State machine, transition tests, metadata recovery tests. | All required and forbidden transitions tested. |
| 6.2 | Capacity and health | Conservative free-capacity calculation, reserve tracking, storage-full warning/stop, bad-block health. | Capacity module and boundary tests. | No overclaim of remaining duration; capacity estimates documented as estimates. |
| 7.1 | BLE V1 | GATT service, capability negotiation, auth/role hooks, live ECG/status/events/control, reconnect behavior. No historical data transfer. | Firmware BLE module, protocol tests. | BLE schema golden tests pass; physical throughput/disconnect behavior measured. |
| 7.2 | USB V1 export | Custom service protocol only if verified board routes native USB; stopped-acquisition rule, resumable transfer, chunk and final digest verification. | USB service and host-side test tool/protocol tests. | Interrupted export resumes correctly; historical export never uses BLE. If routing is absent, record hardware blocker. |
| 8.1 | Security design gate | Specify approved production trust/key provisioning, session authorization, replay/idempotency, signed prescription and firmware update policy. | Security design review and threat model. | No production crypto/key assumptions invented; implementation awaits approved design where needed. |
| 8.2 | Security implementation/tests | Implement approved security design, role enforcement, negative tests and anti-rollback only after design is approved. | Security modules and test evidence. | Unauthorized/expired/replayed commands rejected; keys not hardcoded. |
| 9.1 | System verification | Long-run acquisition, BLE load, USB export, storage-full, resets, low-battery behavior, power/capacity measurements. | Verification report and reproducible logs. | Each test marked PASS/FAIL/NOT RUN; open risks explicit. |
| 9.2 | Release readiness | Trace requirements to tests, close release blockers, archive toolchain and build evidence, review manufacturing/service flows. | Release checklist and handoff package. | No unresolved critical integrity/security/hardware issue silently waived. |
| F.1 | Future lossless compression study | Benchmark representative ECG datasets, compare codec CPU/RAM/latency and exact round-trip; include RAW24 fallback. | Compression evaluation report and recommendation. | Future item only; no compression ratio assumed and no V1 gate. |
| F.2 | Future retention improvement | Use measured compression and verified usable capacity to revisit retention target/hardware storage options. | Updated capacity model and decision proposal. | Requires measured data; 30-day is not a V1 hard gate. |

## Required first implementation sequence

Execute only these packages first: **0.1 → 0.2 → 0.3 → 0.4 → 1.1**. Stop for review after 1.1. Then implement **1.2 → 1.3 → 1.4 → 1.5**, one package at a time. Do not start physical NAND/ADS1293/BLE/USB work until the relevant board and contract gates pass.

## Definition of done for every package

- Scope completed without unrelated refactors.
- Build/tests run with exact commands and results recorded.
- New tests cover normal, boundary and failure paths appropriate to the package.
- Requirements/ICD deviations recorded as issues, not silently changed.
- No secrets or patient data in Git.
- Files changed and rationale summarized.
- Exit gate stated as `PASS`, `FAIL`, or `BLOCKED`.
- Next package proposed, but not automatically started if review is required.
