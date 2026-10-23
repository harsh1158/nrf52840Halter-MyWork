# Fault-Injection Report (WBS 2.3)

Date: 2026-10-23. Level: **host simulation only**. No hardware tested. The NAND and internal-flash behaviour are models (`src/sim/`), so these results show the storage logic is correct against the modelled failure modes, not that the physical part behaves as modelled.

## Method

`tests/host/test_power_fail.c`, run at 4 KB and 2 KB page geometries (8 pages per block, 32 blocks, so block changes, checkpoints and ring wrap happen often).

Workload: event pages that wrap the 4-block ring (ring block erase while stopped), lifecycle checkpoint, start recording, 10 blocks of ECG pages with interleaved event pages (ring full while recording), checkpoint, stop recording, final event page.

For each operation counted in a clean run, a fresh device runs the workload with power cut exactly at that operation, then: recover (mount), check criteria, write 12 more ECG pages and an event page, recover again, check again.

| Campaign | Cut points per geometry | Notes |
|---|---|---|
| NAND program/erase, torn | 123 | Interrupted operation leaves partly programmed/erased data |
| NAND program/erase, completed | 123 | Operation finished but power lost before read-back verification |
| Internal-flash write, applied | 5 | Atomic write landed, then power lost |
| Internal-flash write, lost | 5 | Atomic write dropped |
| Cut during recovery's own checkpoint write | 1 | Then recover again |
| Program failure plus nearby cut | 12 | Consumed page and retry, then cut |

Total: 538 recovery runs, 2,154 checks.

## Acceptance criteria and results

| # | Criterion (owner-approved 2026-10-23) | Result |
|---|---|---|
| 1 | Zero NAND rule violations (program twice, out of order, bad block) before and after recovery | PASS |
| 2 | No invalid page accepted: every page that decodes valid is an acknowledged page or the single in-flight page | PASS |
| 3 | No acknowledged page lost; loss limited to the in-flight page | PASS |
| 4 | No ECG or reserve block erased | PASS |
| 5 | Page sequence continues past the last acknowledged page; writing and a second recovery succeed | PASS |

In 242 runs the in-flight page had fully landed before the cut; recovery kept it (allowed by Storage Spec section 5) and continued the sequence after it.

## Loss budget

Storage loses at most the single in-flight page (never an acknowledged one). The full budget, one page plus 8 frames, also includes the acquisition staging buffer, which is not part of this model: **pending** WBS 4.2/5.2 and physical measurement.

## Not covered (pending)

- Real NAND torn-write and partial-erase behaviour, ECC behaviour and timing: hardware (WBS 4.1).
- In-order page programming rule and factory bad-block marker location: verify in the AS5F38G04SND datasheet.
- Zephyr NVS/ZMS atomicity on nRF52840 internal flash (assumed atomic per record).
- Brown-out during SPI transfer, supply droop, and long-duration wear.
