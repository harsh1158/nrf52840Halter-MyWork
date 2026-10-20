# Environment Audit (WBS 0.2)

Date: 2026-10-21. Host-side read-only inspection; nothing installed or changed. Hardware tests: NOT RUN.

| Item | Command | Observed | Required / documented | Result |
|---|---|---|---|---|
| OS | `uname -a`, `lsb_release -a` | Ubuntu 26.04 LTS (resolute), kernel 7.0.0-38-generic, x86_64 | none stated | OK |
| Python | `python3 --version` | 3.14.4 | none stated | OK |
| CMake | `cmake --version` | 4.2.3 | none stated (Zephyr/NCS minimum to be checked when SDK is present) | OK for host |
| Ninja | `ninja --version` | 1.13.2 | | OK |
| Host compiler | `gcc --version` | gcc 12.5.0 (Ubuntu 12.5.0-9ubuntu1) | C11 or later | OK for host |
| clang | `command -v clang` | Ubuntu clang 21.1.8 | optional (sanitizers/fuzz) | OK |
| clang-format | `command -v clang-format` | present | optional | OK |
| cppcheck | `command -v cppcheck` | not found | optional | gap (optional) |
| git | `git --version` | 2.53.0 | | OK |
| dtc | `command -v dtc` | present | needed by Zephyr | OK |
| pip3 | `command -v pip3` | present | | OK |
| west | `command -v west` | not found | required for NCS | **GAP** |
| ARM GCC / Zephyr SDK | `command -v arm-none-eabi-gcc` | not found; no `~/zephyr-sdk*`, `/opt/zephyr*` | required for target builds | **GAP** |
| NCS | `ls ~/ncs /opt/nordic*` | not found; no `ZEPHYR*`/`NCS*` env vars | v3.2.2 (documented baseline) | **NOT INSTALLED** |
| Zephyr | | not found | 4.2.99 (documented baseline) | **NOT INSTALLED** |
| `jedec,spi-nand` support (OQ-004) | needs SDK source | cannot be checked | | **BLOCKED on SDK** |
| nrfutil / nrfjprog / JLinkExe / openocd | `command -v` | none found | needed to flash/debug | **GAP** |
| Attached board | `lsusb`, `ls /dev/ttyACM* /dev/ttyUSB*` | no nRF/Nordic/UART device; no serial ports | | **No board connected** |
| Serial permission | `id` | user not in `dialout` group | needed for serial console on many distros | note |
| Disk | `df -h .` | 79 GB free | NCS needs tens of GB | OK |

## Conclusions

- **Host-side work (Track A: serializer, CRC, RAW24, NAND simulator, protocol vectors) is unblocked.** Needs only cmake, ninja, gcc/clang, Python.
- **No Zephyr/NCS build is possible** until NCS (west, workspace, toolchain) is installed. Compatibility with NCS v3.2.2 / Zephyr 4.2.99 is therefore unverified.
- **No hardware is attached**, so no board target, pin map or peripheral is verifiable. Board target is not assumed.
- Python 3.14.4 and Ubuntu 26.04 are newer than typical NCS-supported hosts; NCS compatibility with them is unknown and must be checked against NCS v3.2.2 documentation before installing. This is an assumption to verify, not a finding.

## Gaps / decisions needed (ask before action)

1. Install NCS v3.2.2 toolchain and workspace (west, nrfutil toolchain-manager or equivalent). System-wide changes, so approval is needed first.
2. Add user to `dialout` group when a board is connected (system change; approval needed).
3. Install a flash/debug probe tool matching the programmer actually used (unknown).
4. Optional: cppcheck.

## Reproducible command list

```
uname -a; lsb_release -a
python3 --version; cmake --version; ninja --version; gcc --version; git --version
for t in west arm-none-eabi-gcc nrfutil nrfjprog JLinkExe openocd clang-format cppcheck clang dtc; do command -v $t; done
ls -d ~/ncs ~/zephyr* ~/zephyr-sdk* /opt/zephyr* /opt/nordic* ~/.nrfutil ~/.west
env | grep -iE 'zephyr|ncs|west'
lsusb; ls /dev/ttyACM* /dev/ttyUSB*; id; df -h .
```
