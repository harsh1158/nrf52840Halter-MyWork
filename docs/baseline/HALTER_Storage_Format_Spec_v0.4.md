# HALTER Storage Format Specification

**Document ID:** HALTER-SFS-001\
**Version:** 0.4\
**Status:** Candidate design --- hardware validation required\
**Target:** nRF52840 + Alliance Memory AS5F38G04SND-08LIN 8-Gbit serial
NAND\
**SDK baseline:** nRF Connect SDK v3.2.2 / Zephyr 4.2.99

## 1. Purpose

Define the candidate physical page record, integrity rules, allocation
model, recovery procedure, metadata journaling, bad-block handling, and
reclamation behavior for HALTER ECG data. This specification is intended
to guide an implementation that can be unit-tested before hardware is
available. It is not a claim that the format has passed power-loss
testing.

## 2. Confirmed device constraints

The current Alliance Memory datasheet (Rev. 3.2, Jan 2026) lists the
AS5F38G04SND-08LIN as 8 Gbit with a 4,096-byte main page, 256-byte spare
area, 64 pages per block, and 4,096 blocks. The parameter page specifies
one program per page and no partial-page programming support for this
configuration. The device provides internal ECC status. See the
manufacturer datasheet:
https://www.alliancememory.com/wp-content/uploads/AllianceMemory_AS5F_QSPI_NAND_Flash_3V-1Gb-8Gb_1p8V-2Gb-4Gb-8Gb_Ver3.2_Jan2026.pdf

The driver must obey factory bad-block markers and the manufacturer's
restrictions on OOB/spare-area use. Application metadata must not be
written into ECC parity bytes or reserved OOB fields.

## 3. Storage architecture

Use an append-only transaction log managed by a single storage worker.
The worker is the only software component permitted to issue NAND
program, erase, allocation, compaction, or metadata-update operations.
Acquisition, BLE, USB, and application state logic access recordings
through the storage service.

Logical structures include:

-   ECG transaction pages.
-   Metadata journal and allocation records.
-   Segment manifests and assignment-level summaries.
-   Persistent events/diagnostics.
-   Runtime bad-block and storage-health records.

Use a block-level allocator with logical pools, not rigid fixed physical
partitions at this stage. Reserve enough healthy blocks for metadata
rotation, recovery, and safe compaction. Final pool sizes depend on
measured capacity. Thirty-day retention is not a V1 hard requirement.
Lossless compression is a future benchmark item, not an assumed capacity
multiplier.

## 4. Candidate physical page format

Each 4,096-byte main page is one independently verifiable record. The
exact binary serialization must use explicit byte offsets and
endianness; do not cast a C structure directly onto the page.

    Offset          Size Field
  -------- ------------- -----------------------------------------
         0      84 bytes Header
        84   3,996 bytes Payload area, including defined padding
     4,080       4 bytes Commit signature
     4,084       4 bytes CRC-32/IEEE
     4,088       8 bytes Transaction-sequence echo

The 84-byte header contains, in this order: magic (4), format version
(2), header size (2), record type (1), flags (1), lead mode (1),
encoding (1), assignment ID (8), session ID (8), segment ID (8),
transaction sequence (8), first sample sequence (8), sample count (4),
payload length (4), timebase epoch (4), UTC anchor seconds (8), UTC
anchor subsecond nanoseconds (4), and monotonic anchor ticks (8). This
totals 84 bytes. All multi-byte fields are serialized little-endian
unless an interface contract explicitly defines otherwise.

The trailer contains a fixed 4-byte commit signature, a 4-byte CRC-32,
and an 8-byte echo of the transaction sequence. The sequence echo must
match the header. The CRC covers the 84-byte header, the complete
3,996-byte payload area including padding, the commit signature, and the
sequence echo; the CRC field itself is excluded. Total CRC input is
4,092 bytes.

The maximum logical sample/encoded payload length is **3,924 bytes**. The remaining 72 bytes in the page payload area are padding filled with 0xFF and included in the CRC. Separately, the firmware staging design has a maximum **72-byte equivalent of unique uncommitted raw samples in RAM**. These are two distinct quantities that happen to have the same numeric value; padding in flash does not provide RAM buffering. V1 uses RAW24 as the canonical encoding. Future lossless codecs must use an explicit versioned encoding/codec identifier and must never exceed 3,924 bytes; if encoded output is too large or compression is ineffective, store RAW24. The decoder must use declared encoding and lengths, never payload heuristics.

For uncompressed 24-bit data, one transaction contains at most 436
three-channel sample frames (3,924 bytes) or 1,308 one-channel samples
(3,924 bytes). Three-channel frames are interleaved in the channel order
defined by the validated ADS1293 configuration. The V1 canonical raw
representation is signed 24-bit two's-complement samples. Do not
quantize to 16-bit storage in V1 without a separate approved signal-quality
assessment. Future codecs must preserve exact sample reconstruction when
marked lossless. Exact channel
ordering must be recorded in the segment manifest and validated against
the AFE configuration.

## 5. Commit semantics --- refinement of A128

The device permits one program operation per page, so HALTER must not
program an ECG page and later program the same page again to add a
commit marker. The commit signature and CRC are included in the single
initial page-program operation.

A transaction is acknowledged to the application only after:

1.  Page-program completion is reported without program-fail status.
2.  The page is read back.
3.  ECC status is captured and checked.
4.  Header, bounds, commit signature, sequence echo, and CRC pass.

Recovery may accept a fully valid page even if reset occurred before
firmware acknowledged it. This avoids losing a page that was fully
stored just before reset. The transaction identity and sample sequence
prevent duplicate logical data if an operation is retried. If two
physical pages have the same transaction ID and identical content CRC,
treat them as duplicate copies of one logical transaction. If the same
ID maps to conflicting contents, enter a storage-integrity fault state.

This is a self-validating-record design, not a separate
post-verification commit-page protocol. That refinement is required to
respect one-program-per-page and avoid consuming one extra page per ECG
page.

## 6. CRC and ECC rules

Use CRC-32/IEEE (ISO-HDLC) with the standard reflected polynomial
0xEDB88320, initial value 0xFFFFFFFF, and final XOR 0xFFFFFFFF. Verify
the implementation against standard known test vectors. CRC is for
accidental-corruption detection, not authentication.

On every page read, capture NAND ECC status before another operation
changes the status register:

-   No ECC error: continue validation.
-   Correctable ECC error: accept only if application checks pass;
    record telemetry and update storage-health metrics.
-   Uncorrectable ECC error: reject the page as invalid.
-   CRC mismatch or malformed record: reject the page and mark the
    interval/transaction uncertain.

Never claim data integrity based on CRC alone when the NAND reports an
uncorrectable ECC error.

## 7. One-page-equivalent volatile-data loss budget

A126 requires that sudden power loss lose no more than one NAND
page/batch equivalent of recent ECG data. The page transaction is capped
at 3,924 bytes of raw-equivalent samples. While the storage worker owns
the page buffer, acquisition may stage at most 72 additional
raw-equivalent bytes. Therefore the maximum uncommitted sample budget is
3,924 + 72 = 3,996 bytes, one page's payload-area equivalent.

At 2,250 bytes/s for three channels, 72 bytes represent 32 ms. Trigger
the protective acquisition stop before the staging buffer is full,
reserving margin for at least one complete sample frame and the measured
stop latency. At 750 bytes/s for one channel, 72 bytes represent 96 ms.
The worst-case page program/readback operation plus software overhead must be validated to fit within this window. Block erase and compaction are excluded during active acquisition under the V1 policy in section 9. If the staging limit is threatened, stop acquisition safely and record/report a storage-stall fault where possible.

Do not add other queues containing unique uncommitted ECG samples
without including them in this same loss budget. BLE queue copies of
samples do not replace local recording and must not be used as a source
of truth.

## 8. Page program and error handling

-   Program each physical page at most once.
-   Never assume a timed-out program/erase operation was cancelled.
-   On uncertain result, wait for a safe device state or use a supported
    recovery sequence; read/validate the original page if safe.
-   If the page is invalid, treat it as consumed and retry the same
    logical transaction in a different safe page only after conditions
    permit.
-   Preserve the transaction ID and sample sequence across retries.
-   Never overwrite an uncertain page in place.
-   Repeated failures or a threatened loss budget trigger safe
    acquisition stop and a storage fault state.


## 9. Erase and compaction scheduling policy (V1 safety baseline)

- Block erase and compaction are prohibited while ECG acquisition is active in V1. Erase latency and NAND busy time must not consume the bounded acquisition staging budget.
- Before an authorized recording starts, the storage service must have a measured, healthy pool of pre-erased blocks sufficient for its conservative remaining-duration estimate plus recovery/metadata reserve.
- When acquisition is stopped, the storage worker may erase eligible blocks, compact retained records, verify blocks, and replenish the pre-erased pool. It must never erase a block containing retained/unexported data.
- If free pre-erased capacity falls below the hard reserve while recording, firmware must follow the defined storage-warning and safe-stop policy; it must not initiate an erase during acquisition to hide a capacity shortfall.
- This is a conservative V1 policy. Any future erase-during-recording design requires measured worst-case erase latency, a separately sized buffer, and a new verified architecture decision.

## 10. Metadata, manifests, and journal

Use append-only metadata records with the same
single-program/self-validating principles. Small noncritical events may
be batched; critical state transitions must be durably committed before
firmware reports success or performs an irreversible action.

Maintain:

-   A rotating metadata journal with sequence/version information and
    periodic recoverable checkpoints.
-   Segment manifests containing stable identifiers, expected
    transaction sequence range/count, sample/timing boundaries, lead
    configuration, gap records, and integrity summary.
-   Assignment-level summaries linking multiple segments.
-   Allocation and bad-block records.

Do not require mirrored metadata copies in this version. Recovery must
be able to reconcile the journal against independently verifiable ECG
pages. If metadata is uncertain, do not allocate questionable blocks or
erase retained data.

## 11. Startup recovery

1.  Initialize/reset the NAND and verify device identity/status.
2.  Scan factory bad-block markers before programming or erasing blocks.
3.  Recover the latest valid metadata journal/checkpoint.
4.  Scan the relevant append-only region and validate candidate records.
5.  Reconcile transaction sequences, duplicate copies, manifests, and
    allocation state.
6.  Identify gaps and incomplete/invalid records explicitly.
7.  Recalculate healthy capacity, safety reserve, and compaction
    headroom.
8.  Permit recording only after storage, RTC, authorization, remaining
    duration, battery, ECG-front-end, and required lead/contact checks
    pass.

Never fabricate samples or label an incomplete segment as complete.

## 12. Bad blocks, erase, compaction, and reclamation

-   Read the manufacturer's factory bad-block marker at the documented
    location before any program/erase operations.
-   Exclude factory and confirmed runtime bad blocks from allocation.
-   Update runtime bad-block metadata transactionally where possible.
-   Check erase completion and E_FAIL status; perform any required
    post-erase checks before returning a block to the free pool.
-   Prefer erasing blocks only when all valid contents are eligible for
    reclamation.
-   For mixed-content blocks, copy retained transactions to healthy
    destination pages, verify them, commit the metadata relocation,
    confirm source data is no longer needed for recovery, then erase and
    verify the source block.
-   Never erase unexported or otherwise retained data.

Reclamation requires the defined export verification, authorization,
retention, and audit conditions. A host read/copy or cloud upload alone
is insufficient.

## 13. Capacity

The manufacturer lists 4,016 minimum valid blocks out of 4,096. That is
257,024 pages. At 3,924 raw-equivalent bytes/page, the theoretical
maximum sample payload before metadata regions, runtime bad-block
growth, compaction reserve, and other overhead is 1,008,562,176 bytes.

At 250 SPS and 3 bytes/sample/channel:

-   One channel: 750 bytes/s; 30 days requires 1.944 GB.
-   Three channels: 2,250 bytes/s; 30 days requires 5.832 GB.

The current single-device baseline does not meet 30-day raw retention.
Conservative lossless compression results and the actual device count
must be verified before any retention claim. Do not silently make 30
days a V1 guarantee.

## 14. Open items before format freeze

-   Verify exact device revision and parameter page on hardware.
-   Validate CRC API and binary test vectors.
-   Confirm page-program/read/erase timing at the chosen SPI clock.
-   Validate the embedded commit signature and CRC behavior under abrupt
    power loss.
-   Finalize field serialization and channel mapping.
-   Measure compression and retention.
-   Confirm the actual NAND device count and board pin/peripheral map.
-   Complete fault-injection and compaction/recovery tests.


## 13. Future lossless-compression compatibility (A218)

The page format already contains an `encoding` field and a `payload length`; these are mandatory codec-dispatch inputs. Define and maintain a registry of encoding IDs. V1 `RAW24` is the only enabled production storage codec unless a separately reviewed implementation change adds another codec. Unknown IDs, impossible lengths, sample-count mismatches, and decoder failures make the transaction invalid; never guess the encoding.

Before enabling a lossless codec, the implementation must demonstrate exact round-trip equality against RAW24 on representative ECG datasets and edge cases, bounded worst-case output, safe fallback to RAW24, bounded RAM/CPU/energy cost, power-loss recovery, and compatibility with USB archive metadata and host decoders. Compression must reset independently at each transaction boundary or include explicit bounded state/checkpoint metadata. No compressed data may cross transaction boundaries in a way that makes a single damaged transaction prevent decoding later transactions.

BLE live ECG serialization remains its own wire format and is not changed by the NAND codec. USB export framing is also codec-agnostic; the archive manifest must declare the representation and codec version. For V1, a host may request canonical RAW24 export if implemented, otherwise it must receive stored bytes plus a validated codec declaration and schema. The host must never infer or silently convert formats.

Thirty-day retention is a future performance/capacity objective only. Track actual usable capacity and estimated retention, but do not promise a minimum until worst-case retention tests, bad-block/reserve assumptions, and target operating conditions have been validated.
