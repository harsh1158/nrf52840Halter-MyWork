# Environment Audit (WBS 0.2)

Date: 2026-10-21. Initial inspection was read-only. NCS was then installed with owner approval (section 2). Hardware tests: NOT RUN.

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

## 2. NCS installation (owner-approved 2026-10-21)

User-level only; no sudo, no apt changes.

| Step | Command | Result |
|---|---|---|
| nRF Util | download `https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/x86_64-unknown-linux-gnu/nrfutil` to `~/.local/bin` | nrfutil 8.2.1 (350d1fd 2026-08-11); SHA-256 `1cf4bd1d3d64f43a6b9602d8d8e8d647bec0d26d517ba72fd154f95546b50260` |
| SDK manager | `nrfutil install sdk-manager` | OK |
| SDK + toolchain | `nrfutil sdk-manager install v3.2.2` | OK; `~/ncs/v3.2.2`, toolchain `~/ncs/toolchains/927563c840`, ~13 GB |

Newer NCS releases available at install time: v3.2.3-v3.2.6, v3.3.0-v3.3.4, v3.4.0, v3.4.1, v3.5.0-preview4. Baseline v3.2.2 installed as documented; moving versions is a separate decision.

### Observed versions (inside `nrfutil sdk-manager toolchain launch --ncs-version v3.2.2 --`)

| Item | Observed | Baseline | Result |
|---|---|---|---|
| NCS (`git -C nrf describe`) | v3.2.2 | v3.2.2 | MATCH |
| Zephyr (`zephyr/VERSION`) | 4.2.99 (tag ncs-v3.2.2) | 4.2.99 | MATCH |
| west | 1.4.0 | | |
| Zephyr SDK / ARM GCC | Zephyr SDK 0.17.0, arm-zephyr-eabi-gcc 12.2.0 | | |
| Toolchain CMake / Python | 3.21.0 / 3.12.4 (bundled; host CMake 4.2.3 and Python 3.14 not used for NCS) | | |

### SDK source audit

- **`jedec,spi-nand` (OQ-004):** no binding or driver found (`grep -rli "spi.nand|spinand"` over `zephyr/dts/bindings`, `zephyr/drivers/flash`, `nrf/drivers`: no hits). Per feasibility report, a **project-local SPI NAND driver** is required on this baseline.
- **Board target candidate (OQ-001):** in-tree `zephyr/boards/others/promicro_nrf52840` exists, with variants `promicro_nrf52840/nrf52840` and `promicro_nrf52840/nrf52840/uf2`. Its doc describes it as "more of a board type than a unique board, based on Nice!Nano; also referred to as Pro Micro, Promicro, SuperMini nRF52840". Default pinctrl: UART0 TX P0.09 / RX P0.10; I2C0 SDA P1.00 / SCL P0.11; I2C1 SDA P1.04 / SCL P1.06; SPI2 SCK P1.01 / MOSI P1.02 / MISO P1.07. **These are the board definition's defaults, not verified HALTER wiring.** Adoption needs owner confirmation of the clone and its bootloader.

## 3. Sample build checks (toolchain smoke test, not HALTER firmware)

Build dirs in session scratchpad, not in the repo. Command form: `west build -p always -b <board> -d <dir> zephyr/samples/hello_world`.

| Target | Build | Run | Notes |
|---|---|---|---|
| `nrf52840dk/nrf52840` | PASS (FLASH 23,736 B, RAM 6,528 B) | NOT RUN (no hardware) | Nordic DK reference build |
| `promicro_nrf52840/nrf52840/uf2` | PASS (FLASH 47,452 B, RAM 15,544 B); `zephyr.uf2` produced | NOT RUN (no hardware) | Candidate target only |
| `promicro_nrf52840/nrf52840` | PASS (FLASH 47,448 B of 1020 KB) | NOT RUN | |
| `native_sim` (32-bit) | FAIL at link: `cannot find -lgcc` | | Host gcc 12 lacks 32-bit libgcc (gcc-multilib installed is for gcc 15). Fix would need a system package; not done |
| `native_sim/native/64` | PASS | PASS: prints "Hello World! native_sim/native/64", NCS v3.2.2 / Zephyr v4.2.99 banner | Use this for Zephyr host simulation |
| ztest (`samples/subsys/testsuite/integration`) via twister on `native_sim/native/64 --force-platform` | PASS (built) | twister marked "built only"; executable run directly: PROJECT EXECUTION SUCCESSFUL | Twister run mode for 64-bit native_sim to be configured in WBS 1.1/3.1 |

### Remaining gaps

1. 32-bit `native_sim`: needs a 32-bit libgcc matching host gcc (system package; ask first). Not needed if 64-bit is used.
2. No flash/debug tool for the target yet; depends on how the clone is programmed (UF2 drag-drop vs SWD probe).
3. User not in `dialout` group (needed for serial console once a board is attached).

### Reproduce

```
nrfutil sdk-manager toolchain launch --ncs-version v3.2.2 --shell   # then, in ~/ncs/v3.2.2:
west build -p always -b promicro_nrf52840/nrf52840/uf2 -d <out> zephyr/samples/hello_world
west build -p always -b native_sim/native/64 -d <out> zephyr/samples/hello_world && <out>/hello_world/zephyr/zephyr.exe
```

## 4. Decisions (2026-10-22)

- Zephyr host simulation uses `native_sim/native/64`. 32-bit `native_sim` not pursued; no system package installed.
- Owner added user to `dialout`.
