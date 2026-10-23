# Traceability (stub)

Maps requirement IDs to tests. Statuses: `PASS`, `FAIL`, `NOT RUN`. Populated as tests are written; nothing here is evidence until a result is recorded.

| Requirement / contract | Source | Test | Level (host/sim/Zephyr/hardware) | Status |
|---|---|---|---|---|
| CRC-32/IEEE check value and known vectors | Storage Spec v0.4 s6; Checklist s4 | tests/host/test_crc32_raw24.c | host | PASS (2026-10-23) |
| RAW24 encode/decode, sign extension, range | NAND v0.6 s4.3; WBS 1.3 | tests/host/test_crc32_raw24.c | host | PASS |
| Page golden vectors (1-lead, 3-lead, event) at 4 KB and 2 KB match independent generator | NAND v0.6 s4; WBS 1.2 | tests/host/test_page.c, tools/gen_page_golden.py | host | PASS |
| Page bounds: full body, event space, max events | NAND v0.6 s4.3 | tests/host/test_page.c | host | PASS |
| Reject bad magic/version/type/mode/encoding/reserved/ranges/fill/events/missed_count | NAND v0.6 s4.5 | tests/host/test_page.c | host | PASS |
| Reject CRC, signature, sequence-echo, torn page; erased page distinct | NAND v0.6 s4.5 | tests/host/test_page.c | host | PASS |
| Decoder never accepts non-round-tripping data, 2 KB and 4 KB pages (fuzz, 2.77M runs) | WBS 1.4 | tests/fuzz/fuzz_page_decode.c | host fuzz | PASS (60 s run) |
| Page size validation and NAND geometry validation | NAND v0.6 s4 | tests/host/test_page.c | host | PASS |
| Refuse to mount on NAND ID/geometry mismatch | NAND v0.6 s7 | storage (WBS 2.2) | sim | NOT RUN |
| NAND ECC status checked before decode | NAND v0.6 s4.5 | driver (WBS 4.1) | hardware | NOT RUN |
| NAND model: one program per page, block erase, factory bad blocks (violations counted) | WBS 2.1; Storage Spec s8, s12 | tests/host/test_nand_sim.c | sim | PASS (2026-10-23) |
| NAND model: P_FAIL/E_FAIL, ECC corrected/uncorrectable, timeout with completed/torn/not-started outcome | WBS 2.1; Storage Spec s6, s8 | tests/host/test_nand_sim.c | sim | PASS |
| NAND model: power cut during program/erase; torn page never decodes as valid (200 seeds, 2 KB and 4 KB) | WBS 2.1; NAND v0.6 s4.5 | tests/host/test_nand_sim.c | sim | PASS |
| Simulator timing model (8 MHz SPI, datasheet busy times) | WBS 2.1 | tests/host/test_nand_sim.c | sim | PASS (model only; real timing NOT RUN) |
