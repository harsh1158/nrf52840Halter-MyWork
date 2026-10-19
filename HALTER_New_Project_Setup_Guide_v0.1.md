# HALTER New Repository Setup Guide

## What to give Claude Code

Give Claude Code the complete contents of this handoff package, not only the WBS. The architecture depends on the requirements, decision register, ICDs, schemas, storage rules, and test gates agreeing with each other.

### Recommended folder layout

Create a new folder named `HALTER` and place the controlled documents under `docs/baseline/`:

```text
HALTER/
  CLAUDE.md
  CLAUDE_FIRST_PROMPT.md
  HALTER_WBS_v0.1.md
  docs/
    baseline/
      README.md
      CLAUDE_START_HERE.md
      HALTER_Product_Requirements.md
      HALTER_Embedded_SRS.md
      HALTER_Android_SRS.md
      HALTER_Interface_Contracts.md
      HALTER_Architecture_Decision_Register_v0.5.md
      HALTER_Firmware_Architecture_v0.2.md
      HALTER_Storage_Format_Spec_v0.4.md
      HALTER_Storage_Verification_Plan_v0.1.md
      HALTER_BLE_Interface_Control_Document_v0.2.md
      HALTER_BLE_Wire_Schema_v0.1.json
      HALTER_USB_Interface_Control_Document_v0.1.md
      HALTER_Hardware_Feasibility_Report_v0.2.md
      HALTER_Implementation_Plan_v0.3.md
      HALTER_Implementation_Readiness_Checklist_v0.1.md
      HALTER_Future_Work_Register_v0.1.md
      HALTER_Open_Questions.md
    environment_audit.md
    hardware_evidence.md
    hardware_blockers.md
  firmware/
  portable/
  tests/
  tools/
```

Keep the baseline documents unchanged as the reviewed starting snapshot. If a decision changes, update the decision register and version the affected specification rather than silently rewriting history. `CLAUDE.md` at repository root should contain the project rules and point to `docs/baseline/`.

## Development cadence

1. Open the new `HALTER` folder in Claude Code.
2. Paste the contents of `CLAUDE_FIRST_PROMPT.md`.
3. Review the result of WBS 0.1 before authorizing the next package.
4. Ask Claude to execute exactly one WBS item at a time and return its exit-gate status.
5. Review diffs and test output; commit each accepted work package to Git.
6. Keep board-dependent work blocked until the actual board revision, schematic/pinout, NAND count/topology, ADS1293 wiring and USB routing are evidenced.

## What human-provided hardware evidence is eventually needed

Not needed to create the initial repository or start host-side portable tests, but required before physical integration:

- Exact Pro Micro nRF52840 vendor/product/revision and schematic or official pinout.
- Exact NAND part number/revision, quantity, bus wiring, chip select, and relevant datasheet.
- ADS1293 board/IC wiring, DRDY pin, SPI wiring, lead configuration and power/reset signals.
- USB D+/D− routing and connector/interface details.
- Battery type, power path and measurement points.
- Any Android app protocol implementation or test hardware, when available.

Do not paste production private keys, device credentials, real patient recordings, or other secrets into Claude.
