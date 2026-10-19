# HALTER Architecture Decision Register

**Version:** 0.5\
**Status:** Working baseline for implementation planning\
**Last updated:** 2026-10-19

## Status vocabulary

-   **Adopted:** Current working architecture decision; still subject to
    verification where noted.
-   **Selected, validate:** Chosen direction with a hardware/software
    validation dependency.
-   **Open:** Requires evidence or a critical product/hardware input.
-   **Deferred:** Intentionally outside the earliest demo, not
    necessarily excluded from production.

## 1. Platform and acquisition

  -----------------------------------------------------------------------
  ID                      Decision                Status
  ----------------------- ----------------------- -----------------------
  A119                    nRF52840 production     Selected, validate
                          target; ADS1293 initial 
                          AFE; Alliance           
                          AS5F38G04SND-08LIN      
                          8-Gbit NAND retained    
                          subject to feasibility. 

  A120                    Start with standard SPI Selected, validate
                          (SPIM) for NAND.        

  A121                    Dedicated SPI bus for   Selected, validate
                          NAND and separate SPI   
                          bus for ADS1293,        
                          subject to              
                          peripheral/pin          
                          availability.           

  A148                    Hardware-timed          Adopted, validate
                          acquisition using       
                          ADS1293 data-ready      
                          behavior where          
                          supported, plus         
                          monotonic MCU timebase. 

  A149                    Detect sample           Adopted
                          discontinuities;        
                          explicitly mark gaps;   
                          never fabricate         
                          samples.                

  A150                    Separate monotonic      Adopted
                          acquisition timing from 
                          UTC wall-clock mapping. 

  A164--A165              Lead-aware disconnect   Adopted, validate
                          detection and validated 
                          recovery; three-lead    
                          continuation only if    
                          hardware/clinical       
                          requirements support    
                          it.                     
  -----------------------------------------------------------------------

## 2. Storage pipeline and format

  -----------------------------------------------------------------------
  ID                    Decision                  Status
  --------------------- ------------------------- -----------------------
  A122                  Bounded RAM buffering     Adopted
                        plus dedicated storage    
                        worker; acquisition never 
                        waits for NAND.           

  A123                  Prevent overflow by       Adopted
                        design; if storage blocks 
                        and integrity is          
                        threatened, stop safely   
                        and report the fault.     

  A124                  Bounded operation timeout Adopted
                        and safe recovery; never  
                        assume in-progress        
                        program/erase was         
                        cancelled.                

  A125                  Transactional batches     Adopted
                        aligned to NAND geometry; 
                        volatile uncommitted data 
                        is bounded.               

  A126                  Maximum recent-data loss  Selected, validate
                        target: one NAND          
                        page/batch equivalent.    

  A127                  Recover independently     Selected
                        verifiable data; mark     
                        unrecoverable intervals;  
                        never fabricate samples.  

  A128, refined by A202 Embedded commit signature Adopted candidate;
                        and CRC in the same       power-loss tests
                        one-time-program page;    required
                        acknowledge only after    
                        status/read-back          
                        validation. Do not        
                        program a page twice or   
                        consume a separate commit 
                        page per ECG page.        

  A129                  NAND ECC plus application Selected
                        CRC-32.                   

  A130                  Distinguish isolated      Selected
                        record corruption from    
                        broader storage faults;   
                        stop when data            
                        integrity/availability is 
                        at risk.                  

  A131                  Hybrid bad-block          Selected
                        management: factory       
                        markers plus persistent   
                        runtime table and         
                        recovery scan.            

  A132                  Transactional metadata    Selected
                        journal with recovery     
                        scan; no mandatory        
                        mirrored metadata copy.   

  A133--A144            Fixed reserve plus        Adopted, size by
                        dynamic capacity          measurement
                        calculation; adaptive     
                        warnings; hard safety     
                        stop; verify erase before 
                        reuse.                    

  A134--A136            Append-only transaction   Adopted
                        log, separate metadata    
                        structures, safe          
                        compaction, stable        
                        logical identifiers.      

  A137                  Resumable export from     Selected
                        last verified transaction 
                        with stable IDs and       
                        duplicate detection.      

  A138                  Prevent software-caused   Adopted
                        incomplete recordings; if 
                        hardware faults still     
                        make data unrecoverable,  
                        explicitly mark gaps and  
                        never claim completeness. 

  A139--A141            Segment manifest plus     Selected
                        assignment summary;       
                        rotating metadata region  
                        and complementary         
                        recovery information.     

  A145--A146            Adaptive scheduling with  Selected
                        acquisition priority;     
                        early warning for slow    
                        NAND operations and       
                        bounded recovery.         

  A147                  Single-writer storage     Adopted
                        architecture; all NAND    
                        mutations owned by one    
                        storage worker.           

  A194--A198            Lossless compression      Adopted
                        evaluation, capacity      
                        feasibility gate, storage 
                        benchmarks,               
                        fault-injection plan, and 
                        release evidence.         

  A202                  Candidate 4,096-byte      Candidate, validate
                        page: 84-byte header,     
                        3,996-byte payload area,  
                        16-byte trailer; max      
                        logical payload 3,924     
                        bytes; 72-byte padding    
                        and 72-byte staging       
                        guard.                    

  A203                  CRC-32/IEEE over full     Adopted, test vectors
                        record except CRC field;  required
                        reject                    
                        malformed/uncorrectable   
                        records; corrected ECC    
                        requires telemetry.       

  A204                  Recover valid pages after Adopted
                        reset even if firmware    
                        had not acknowledged      
                        them; never reuse         
                        uncertain page in place.  

  A205                  Logical block pools with  Adopted
                        fixed safety reserves and 
                        dynamic usable-capacity   
                        calculation; no fixed     
                        region sizes until sizing 
                        is complete.              

  A206                  Project-local SPI NAND    Adopted, source audit
                        driver on current SDK     required
                        unless the installed tree 
                        proves compatible generic 
                        support exists.           

  A207                  Bound all uncommitted ECG Adopted, hardware
                        data to 3,996             validation required
                        raw-equivalent bytes:     
                        3,924-byte transaction    
                        plus at most 72 bytes     
                        staging. Stop safely      
                        before staging exceeds    
                        its limit.                

  A208--A210            Conservative timing       Adopted
                        thresholds; resolve       
                        uncertain operations      
                        before retry; build a     
                        fault-injectable storage  
                        model before hardware     
                        reliance.                 

  A211                  Implement RAW24 first;    Adopted sequence
                        benchmark delta+Rice as   
                        optional lossless         
                        compression; raw fallback 
                        if output is too large.   

  A212                  30-day retention remains  Superseded as V1 gate; future objective
                        a feasibility target, not 
                        a proven current-device   
                        capability.               
  -----------------------------------------------------------------------

## 3. Lifecycle, security, and interfaces

  -----------------------------------------------------------------------
  ID                    Decision                  Status
  --------------------- ------------------------- -----------------------
  A86--A88              Local recording continues Adopted
                        across BLE disconnection  
                        when safe; live stream    
                        resumes from current      
                        time; preserve historical 
                        timestamps and sample     
                        sequences.                

  A97                   Reclamation requires      Selected
                        verified transfer plus    
                        authorization and audit;  
                        retain data if            
                        verification/auth/audit   
                        fails.                    

  A101--A105            Storage-full stop,        Adopted, validate
                        low-battery safety,       thresholds
                        power-loss recovery, and  
                        lead-aware handling.      

  A107--A118            Critical faults restrict  Adopted working policy
                        operation; recoverable    
                        reset/charge/storage      
                        conditions may resume     
                        under explicit gates;     
                        service-only fault        
                        correction;               
                        severity-based            
                        diagnostics.              

  A108/A159/A213        Auto-resume only for the  Adopted working policy
                        same valid assignment     
                        after recovery checks.    
                        Expiry/revocation,        
                        invalid RTC, unresolved   
                        remaining duration,       
                        incomplete storage        
                        recovery, critical        
                        faults, manual stop, and  
                        manual pause block        
                        automatic resume.         
                        RTC-fault recovery        
                        requires authorized time  
                        restoration and explicit  
                        resume.                   

  A151--A155            BLE data path is          Adopted
                        asynchronous; separate    
                        ECG/status/events;        
                        prioritize                
                        control/critical status;  
                        versioned protocol and    
                        capability negotiation.   

  A156--A159            Authorized service        Adopted
                        interface, explicit state 
                        machine, safe             
                        configuration boundaries, 
                        cause-dependent automatic 
                        resume.                   

  A160--A168            Battery monitoring,       Adopted, validate
                        power-loss recovery, lead thresholds
                        handling, health          
                        diagnostics, persistent   
                        event history,            
                        critical-event priority.  

  A169--A175            Signed updates,           Adopted architecture;
                        anti-rollback, production implementation required
                        signing key separation,   
                        recoverable updates,      
                        device-side               
                        authorization,            
                        traceability.             

  A176--A179            Custom USB export         Selected, board routing
                        protocol; acquisition     required
                        stopped during export;    
                        authenticated service     
                        export; resumable         
                        verified transfer.        

  A180--A184            Cloud networking remains  Adopted
                        outside firmware; cloud   
                        upload/clinical           
                        processing are distinct   
                        from local export         
                        verification; cloud       
                        status alone does not     
                        authorize reclamation.    

  A185--A189            Version-controlled shared Adopted
                        interface contract,       
                        schemas/test vectors,     
                        safe BLE reconnect,       
                        capability negotiation,   
                        traceable artifacts.      

  A190--A193            Hardware, capacity,       Adopted
                        power, and release        
                        verification gates.       

  A199--A201            Architecture freeze       Adopted
                        criteria, controlled      
                        change process,           
                        requirement-to-test       
                        traceability.             
  -----------------------------------------------------------------------

### A214 — BLE live/control versus USB historical export (confirmed)

- **Decision:** BLE V1 supports live ECG monitoring, status/events, and authorized control. USB custom service protocol is the sole V1 path for bulk historical ECG export.
- **Reconnect behavior:** Start a new live stream at the current acquisition point; do not replay stored ECG samples as live data.
- **Data safety:** Live BLE delivery or BLE command success never counts as historical-export verification and never authorizes NAND reclamation. USB export must be resumable and integrity-verified; reclamation remains a separate authenticated/audited operation.
- **Rationale:** Keep BLE behavior focused on low-latency monitoring/control and use USB for reliable bulk transfer.
- **Status:** Product-level decision confirmed. Draft BLE schemas are specified in A215; draft USB framing is specified in A216. Production security and hardware/host validation remain open.

## 4. Important supersessions and conflicts

1.  The earlier draft SRS used nRF52833 and assumed no native USB. A119
    selects nRF52840; documents must reflect native USB Full Speed while
    keeping board routing open.
2.  Earlier draft text prohibited automatic resume after every reset.
    A108/A159 supersede this with cause-dependent automatic resume only
    when the same assignment remains valid and every check passes.
3.  A128 was initially described as a post-verification commit marker.
    The physical NAND permits one program per page, so A202 refines the
    mechanism: embed commit signature and CRC in the one-time page
    program; acknowledge only after verification and recover by validity
    checks.
4.  A66's older "fresh start after storage reclamation" direction is
    superseded for a still-valid assignment by A114: automatic resume
    after verified authorized reclamation and all checks.
    Expiry/revocation still require new authorization.
5.  One-page-equivalent data-loss target depends on the 72-byte staging
    guard, a bounded operation path, and hardware fault-injection
    evidence. It is not yet proven.

## 5. Critical open inputs and validation gates

-   Exact Zephyr board target and pin map for the selected nRF52840 Pro
    Micro variant.
-   Exact number of NAND devices and chip-select wiring in the intended
    BOM.
-   Actual NCS source tree and availability/compatibility of generic
    NAND support.
-   Actual NAND ID/parameter page, program/read/erase timing, ECC
    behavior, and bad-block scan.
-   Actual retention achievable with final NAND BOM, usable capacity, and measured workload; 30 days is a future objective, not a V1 hard requirement.
-   Measured compression ratio, worst-case encoded size, RAM, and CPU
    cost.
-   ADS1293 channel mapping, data-ready behavior, and three-lead
    feasibility.
-   USB routing/connector and measured custom-protocol throughput.
-   Battery type, power budget, voltage sag, and safe-stop margin.
-   Production credential provisioning, cryptographic encoding, and
    firmware update partitioning.

## 6. Governing rule

A decision may be marked implemented/verified only when evidence exists.
Architecture choices, assumptions, and hardware validation results must
remain distinguishable. Claude must not claim physical hardware behavior
based only on a successful compile or simulator test.


### A215 — BLE V1 payload schema and role enforcement baseline

- **Decision:** Freeze draft V1 byte layouts for capabilities, status, event notifications, time anchors, and core command payloads in `HALTER_BLE_Wire_Schema_v0.1.json`; use explicit field serialization and length validation, never native C struct casts.
- **Role baseline:** Patient app may read status/live data and request lifecycle operations only when explicit authorization claims and lifecycle gates permit. Service app additionally receives authorized configuration/time/prescription/diagnostic functions. Firmware is the permission authority. Reclamation and historical export are not BLE operations in V1.
- **Security boundary:** The schema reserves authorization handshake opcodes, but production cryptography, credential provisioning, claim format, rotation/revocation, and offline behavior remain release-blocking security design items. Test credentials/providers must be isolated from production.
- **Status:** Draft protocol contract; host serialization tests required before app/firmware integration.

### A216 — USB V1 transfer framing and resumability baseline

- **Decision:** Define a vendor-specific USB Full-Speed bulk protocol in `HALTER_USB_Interface_Control_Document_v0.1.md`, with a 32-byte explicit frame header, bounded payloads, per-frame CRC-32/IEEE, 4,096-byte export data chunks, stable transfer/archive identity, offset-based resume, destination verification, and a final archive SHA-256 digest. USB endpoints use 64-byte Full-Speed bulk packets; USB transfer framing is independent of endpoint packet boundaries.
- **Host baseline:** Windows should use a WinUSB-compatible vendor interface if the device descriptors/stack support it; Linux/macOS use a compatible libusb backend. This is a design target, not a claim that board firmware or OS binding is already proven. Avoid requiring administrator rights where feasible.
- **Safety:** Export only while acquisition is stopped. Host ACK means a chunk has been written and locally verified, not that the entire archive is complete. Complete archive verification and separately authenticated reclamation authorization are required before source data can be reclaimed.
- **Status:** Draft protocol; board USB routing, descriptors/driver binding, throughput, and production authentication remain validation gates.

### A217 — No erase/compaction during active acquisition in V1

- **Decision:** Block erase and compaction are prohibited while ECG acquisition is active in V1. Recording may allocate only from a verified pre-erased block pool. Erase/compaction/replenishment occur while acquisition is stopped. If reserve capacity becomes insufficient, firmware warns and performs the defined safe stop rather than erasing during acquisition.
- **Rationale:** NAND erase latency is not bounded by the 72-byte-equivalent staging budget; excluding erase/compaction avoids introducing an unproven acquisition-loss path.
- **Trade-off:** A recording may stop earlier when pre-erased capacity is exhausted. Reserve sizing and user-visible warnings must be validated. Any future erase-during-recording design requires a larger measured buffer and a new architecture decision.
- **Status:** V1 engineering baseline; verify with storage model and hardware timing tests.


### A218 — V1 retention target and future lossless-compression extensibility (confirmed)

- **Decision:** Thirty-day local ECG retention is not a hard V1 release requirement and must not be represented as a guaranteed capability. V1 shall report measured/estimated remaining capacity honestly and shall never silently overwrite unarchived recordings.
- **Current authoritative sample representation:** Preserve signed 24-bit ADC samples as the canonical RAW24 stored representation for V1. Do not introduce 16-bit quantization or reduce the 250 SPS/channel target as a storage workaround without a separate signal-quality and clinical-use assessment.
- **Future work item:** Benchmark lossless compression using representative one- and three-channel ECG captures, including noisy/artifact-rich and worst-case data. Evaluate compression ratio distribution, worst-case expansion, CPU cycles, RAM, energy, page/transaction latency, recovery behavior, and effective retention. No compression ratio is assumed until measured.
- **Architecture requirement:** Keep storage payload encoding explicit and versioned; carry encoding/codec identifier, uncompressed logical length, encoded payload length, sample count, channel count/order, and format version in the transaction metadata. A decoder must validate lengths and integrity before exposing samples. Compression must be independently decodable at bounded transaction/segment boundaries, and encoded output must never exceed the page payload limit. If compression is ineffective or overflows the limit, store RAW24.
- **Interface requirement:** BLE live sample format and USB archive transport framing remain independent of the NAND storage codec. USB export must identify the stored codec/format in archive metadata and either export the encoded bytes with sufficient schema/decoder identification or export a validated canonical RAW24 representation. Host software must not infer codec from payload contents.
- **Compatibility:** Future codecs require a new codec ID/version and golden test vectors. Unknown codecs must be rejected clearly by decoders/host tools; records must not be silently misinterpreted. Existing RAW24 records remain readable.
- **Status:** Product decision confirmed; implementation and compression benchmark deferred. The storage/ICD metadata fields should be reserved and documented now.


### A219 — Contract consistency and staged implementation gate

- **Decision:** Use the implementation-readiness checklist as the cross-document gate before subsystem integration. Storage, BLE, USB, and Android contracts must agree on identities, sample indexes, time validity, data gaps, versioning, error handling, and authorization boundaries.
- **Protocol boundaries:** BLE live samples remain signed RAW24 in V1; NAND uses versioned RAW24 storage records; USB archive/frame semantics must not depend on physical NAND page layout. Future lossless storage codecs must be explicitly identified in metadata and must not require changing BLE notification framing.
- **Idempotency:** A BLE `request_id` is scoped to an authenticated application session. Firmware must not execute a duplicate request twice within that session. State-changing operations must also be guarded by durable lifecycle state and persisted transition/audit records so reconnect/reset cannot accidentally repeat a transition. Do not claim durable request replay protection until it is implemented and tested. USB transfer identity and request deduplication are scoped to stable `transfer_id` plus sequence and request content; conflicting reuse is rejected.
- **Validation status:** Documentation consistency and host golden-vector tests are prerequisites; board-dependent behavior remains unverified until the actual BOM/schematic and hardware are available. No additional product decision is required for the next portable implementation stage.
- **Status:** Adopted implementation-process decision.
