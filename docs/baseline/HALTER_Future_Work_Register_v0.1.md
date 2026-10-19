# HALTER Future Work Register

**Version:** 0.1  
**Status:** Planning backlog; not a V1 release gate

## FW-001 — Lossless ECG compression benchmark (A218)

**Goal:** Determine whether a lossless codec can materially improve usable ECG retention without compromising signal fidelity, recovery safety, energy, or engineering complexity.

**Baseline:** V1 canonical stored samples remain signed 24-bit RAW24 at the target 250 SPS/channel. Do not quantize to 16-bit or reduce sample rate as an unapproved storage optimization.

**Evaluate:** RAW24 baseline versus candidate delta encoding plus Rice/Golomb-style coding and other suitable bounded lossless codecs. Candidate algorithms are experiments, not preselected production dependencies.

**Dataset:** Representative one- and three-channel captures, clean signals, baseline wander, motion/artifact/noisy intervals, clipping/saturation cases, and worst-case/adversarial sequences. Preserve dataset provenance and test vectors.

**Metrics:** Compression ratio distribution, worst-case encoded size, exact round-trip equality, CPU cycles, peak RAM, encode/decode latency, energy, flash program rate/latency, effective usable retention, corruption containment, and recovery after reset/power loss.

**Required architecture compatibility:**
- Explicit codec ID and version; never infer codec from payload bytes.
- Explicit encoded and decoded logical lengths, sample count, channel count/order, and format version.
- Transaction-local bounded decoder state; a damaged transaction must not block decoding later transactions.
- Mandatory RAW24 fallback whenever compression expands data or exceeds the transaction payload limit.
- BLE live wire format remains independent from NAND encoding. USB archive metadata must identify the stored encoding or export canonical RAW24 with an explicit declaration.
- Unknown codec IDs fail closed with a clear error. Existing RAW24 records remain readable.
- No retention promise based on average compression ratio alone; use conservative validated capacity assumptions.

**Acceptance:** Exact sample-by-sample reconstruction for all accepted vectors; bounded worst-case output; acceptable resource/energy cost on target hardware; verified recovery behavior; golden vectors shared with host decoder; documented measured retention range. Approval of a codec for production requires a separate architecture decision and verification evidence.

## FW-002 — Revisit local retention capacity

After FW-001 results and final NAND BOM/topology are known, calculate usable capacity including factory/runtime bad blocks, metadata rotation, safety reserves, and operational overhead. Thirty-day retention is a future objective, not a V1 hard limit.
