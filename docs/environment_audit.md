# Environment Audit (template - completed in WBS 0.2)

Status: **NOT RUN**. Record observed values only; do not claim a version is installed until verified.

| Item | Command | Observed | Required / documented | Result |
|---|---|---|---|---|
| OS | `uname -a`, `lsb_release -a` | | | |
| Python | `python3 --version` | | | |
| CMake | `cmake --version` | | | |
| Ninja | `ninja --version` | | | |
| Host compiler | `gcc --version` | | | |
| west | `west --version` | | | |
| ARM GCC / Zephyr SDK | `arm-none-eabi-gcc --version` | | | |
| NCS version | | | v3.2.2 (documented baseline) | |
| Zephyr version | | | 4.2.99 (documented baseline) | |
| `jedec,spi-nand` support (OQ-004) | | | | |
| Flash/debug tools (nrfutil, J-Link) | | | | |

## Gaps and blockers

## Reproducible command list
