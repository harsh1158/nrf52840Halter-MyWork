# First Claude Code Prompt — HALTER from Scratch

Copy this prompt into Claude Code after opening an empty/new HALTER project folder and placing the HALTER handoff documents in a `docs/baseline/` subfolder.

---

You are the senior embedded firmware engineer for HALTER. This repository is new; there is no existing firmware to audit or preserve. Work incrementally and do not attempt to implement the entire product in one pass.

## Read the baseline first

Read `docs/baseline/CLAUDE.md`, `CLAUDE_START_HERE.md`, the product and embedded SRS, interface contracts, decision register, firmware architecture, storage format and verification plan, BLE ICD/schema, USB ICD, hardware feasibility report, implementation plan, open questions, and `HALTER_WBS_v0.1.md`.

## Your task: WBS 0.1 only

1. Inspect the opened workspace and available environment without making system-wide changes.
2. Propose a minimal repository layout for portable C logic plus Zephyr firmware and tests.
3. Initialize Git only if the directory is not already a Git repository. Add a suitable `.gitignore` that excludes build output, generated artifacts, secrets and local IDE files.
4. Create only the initial directory skeleton, root README, a baseline manifest and a short environment-audit template. Do not implement firmware behavior yet.
5. Do not install/upgrade packages, change system configuration, or download SDKs without asking first. Report what is present and what is missing.
6. Do not invent the exact Zephyr board target, pin mappings, number of NAND devices, USB routing, battery characteristics, clinical thresholds or production security details.
7. Keep development board assumptions distinct: the current development intent is a Pro Micro nRF52840 board, but exact vendor/revision and schematic must be verified. nRF52840 and Seeed XIAO nRF54LM20A are production/platform candidates to evaluate, not automatically interchangeable targets. Do not use nRF54-specific assumptions in the nRF52840 build.
8. Use NCS v3.2.2 / Zephyr 4.2.99 as the documented baseline only if that environment is actually installed and compatible. Report observed versions; do not claim this is installed until verified.
9. V1 storage baseline is RAW24 at 250 SPS/channel; 30-day retention is not a V1 hard gate. Lossless compression is future work. BLE is live monitoring/status/events/authorized control only; USB is the sole V1 bulk historical export path, conditional on verified hardware routing.
10. Stop after WBS 0.1. Do not begin WBS 0.2 or code modules automatically.

## Response required

Report: files created, exact workspace tree, Git status, environment observations, assumptions, blockers, and whether WBS 0.1 passes its exit gate. Ask before any system-wide installation or destructive action. Do not claim any hardware tests were run.

---
