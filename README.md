# HALTER - nRF52840 ECG Holter Firmware

New firmware repository. **No firmware behavior is implemented yet.** Nothing here is clinically validated, production-secure, or hardware-verified.

## Layout

| Path | Purpose |
|---|---|
| `src/<module>/`, `include/halter/<module>/` | Portable C logic by module: `common/` (status, version), `util/` (little-endian, CRC-32, RAW24), `flash/` (NAND page format, geometry, device interface), `storage/` (engine, metadata store interface), `sim/` (host-only NAND and internal-flash models). Later: `ble/`, `usb/`, `afe/`. No Zephyr headers. |
| `tests/host/` | Host-side unit, golden-vector and fault-injection tests. |
| `firmware/` | Zephyr/NCS application. Empty until WBS 3.1 (needs verified board and SDK). |
| `tools/` | Host-side helper and test tools. |
| `docs/baseline/` | Controlled handoff snapshot. Do not edit; version approved changes. |
| `docs/` | Working documents: plan, audit, evidence, manifest, traceability. |

## Working documents

- `CLAUDE.md`, `HALTER_WBS_v0.1.md` - rules and work breakdown (controlling).
- `docs/development_plan.md` - working plan layered on the WBS.
- `docs/baseline_manifest.md` - baseline document hashes.
- `docs/environment_audit.md` - environment audit template (filled in at WBS 0.2).
- `docs/traceability.md` - requirement-to-test status.
- `docs/specs/` - draft NAND layout, BLE ICD and USB ICD (candidates for review).

## Conventions

- Every public API returns an explicit error/status enum; uncertain storage or authorization state is never reported as success.
- Explicit byte offsets and little-endian helpers; no native struct casts or implicit padding.
- No secrets, patient data, SDK copies or build output in Git.
- Test results are `PASS`, `FAIL` or `NOT RUN`.

## Host build and tests

```
tools/check.sh            # gcc, gcc + ASan/UBSan, clang, clang + libFuzzer stub; build output in build/
```

Single build:

```
cmake -S . -B build/gcc -G Ninja
cmake --build build/gcc
ctest --test-dir build/gcc --output-on-failure
```

Options: `-DHALTER_SANITIZE=ON`, `-DHALTER_FUZZ=ON` (needs `CC=clang`), `-DHALTER_WERROR=OFF`.

Firmware (Zephyr, NCS v3.2.2, board `promicro_nrf52840/nrf52840/uf2`):

```
tools/build_fw.sh         # build; image at build/fw/zephyr/zephyr.uf2
tools/flash_fw.sh         # flash via UF2 bootloader (1200-baud touch, or double-tap RST to GND first)

# DESTRUCTIVE NAND bench test (blocks 4080-4085), separate build dir; reflash normal build afterwards:
tools/build_fw.sh build/fw-bench -DCONFIG_HALTER_NAND_BENCH=y
tools/flash_fw.sh build/fw-bench/zephyr/zephyr.uf2
```

BLE bench test (PC Bluetooth, see tool header for pairing): `build/venv/bin/python tools/ble_live_test.py 30`

USB export (Linux; once: install `tools/udev/70-halter.rules`, see file header):

```
build/venv/bin/python tools/usb_export.py list
build/venv/bin/python tools/usb_export.py export SESSION out.bin     # resumable
python3 tools/halter_archive.py out.bin --csv out.csv                  # verify and convert
```

Console: USB CDC ACM, `/dev/ttyACM0`, any baud except 1200 (1200 enters the bootloader in engineering builds).

## Status

WBS 0.1 to 0.4, 1.1 to 1.3, 2.1 to 2.3 done (host/simulation only). See `docs/fault_injection_report.md`. Draft specs for review in `docs/specs/`. Next: WBS 1.2.
