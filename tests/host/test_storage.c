/* WBS 2.2: storage engine on the NAND and internal-flash simulators. */
#include <stdio.h>
#include <string.h>

#include "test_harness.h"

#include "halter/sim/kv_sim.h"
#include "halter/sim/nand_sim.h"
#include "halter/storage/storage.h"
#include "storage_fixture.h"

static void test_unformatted_then_format(void)
{
    fx_setup(1);
    halter_storage_recovery_t rep;
    CHECK_EQ(halter_storage_mount(&fx.st, &rep), HALTER_ERR_ERASED);
    CHECK_EQ(halter_storage_format(&fx.st), HALTER_OK);
    CHECK_EQ(halter_storage_format(&fx.st), HALTER_ERR_STATE); /* never reformat */
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK_EQ(rep.pages_valid, 0);
    CHECK_EQ(rep.metadata_rebuilt, 0);
    /* Layout: ring = blocks 0..3, reserve = 4..5, ECG from 6. */
    CHECK(fx.st.ring[0] == 0 && fx.st.ring[3] == 3);
    CHECK(fx.st.reserve[0] == 4 && fx.st.reserve[1] == 5);
    CHECK_EQ(fx.st.ecg_block, 6);
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_write_recover_continue(void)
{
    fx_setup(1);
    fx_format();
    /* Span several blocks and at least one checkpoint interval. */
    uint32_t n = fx.geo.pages_per_block * 10u + 3u;
    for (uint32_t i = 0; i < n; i++) {
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
    }
    halter_storage_recovery_t rep;
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    /* Recovery scans forward from the checkpoint block only: bounded work. */
    CHECK(rep.pages_valid >= 1u);
    CHECK(rep.pages_valid <= fx.geo.pages_per_block * (HALTER_STORAGE_CHECKPOINT_INTERVAL + 1u));
    CHECK_EQ(rep.pages_invalid, 0);
    CHECK_EQ(fx.st.page_sequence, (uint16_t)n);
    for (uint32_t i = 0; i < 20u; i++) {
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
    }
    CHECK(fx_verify_all());
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_checkpoint_interval(void)
{
    fx_setup(1);
    fx_format();
    uint32_t before = fx.st.stats.checkpoints;
    uint32_t blocks = HALTER_STORAGE_CHECKPOINT_INTERVAL * 2u;
    for (uint32_t i = 0; i < blocks * fx.geo.pages_per_block + 1u; i++) {
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
    }
    CHECK_EQ(fx.st.stats.checkpoints - before, 2);
    fx_teardown();
}

static void test_factory_bad_blocks_skipped(void)
{
    fx_setup(1);
    halter_nand_sim_mark_factory_bad(fx.nand, 1);  /* would have been a ring block */
    halter_nand_sim_mark_factory_bad(fx.nand, 8);  /* ECG block */
    fx_format();
    CHECK(fx.st.ring[0] == 0 && fx.st.ring[1] == 2 && fx.st.ring[3] == 4);
    CHECK(fx.st.reserve[0] == 5 && fx.st.reserve[1] == 6);
    for (uint32_t i = 0; i < fx.geo.pages_per_block * 4u; i++) {
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
    }
    CHECK_EQ(fx_violations(), 0); /* never touched block 1 or 8 */
    CHECK(fx_verify_all());
    halter_storage_recovery_t rep;
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK_EQ(rep.pages_valid, fx.geo.pages_per_block * 4u);
    fx_teardown();
}

static void test_program_failure_retries_next_page(void)
{
    fx_setup(1);
    fx_format();
    CHECK_EQ(fx_write_ecg(), HALTER_OK);
    halter_nand_sim_fail_program(fx.nand, fx.st.ecg_block * fx.geo.pages_per_block + fx.st.ecg_index);
    CHECK_EQ(fx_write_ecg(), HALTER_OK);
    CHECK_EQ(fx.st.stats.pages_consumed, 1);
    CHECK_EQ(fx_write_ecg(), HALTER_OK);
    halter_storage_recovery_t rep;
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK_EQ(rep.pages_valid, 3);
    CHECK_EQ(rep.pages_invalid, 1); /* reported as a gap, never reused */
    CHECK(fx_verify_all());
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_block_retired_after_two_failures(void)
{
    fx_setup(1);
    fx_format();
    CHECK_EQ(fx_write_ecg(), HALTER_OK);
    uint32_t blk = fx.st.ecg_block;
    uint32_t base = blk * fx.geo.pages_per_block;
    halter_nand_sim_fail_program(fx.nand, base + 1u);
    CHECK_EQ(fx_write_ecg(), HALTER_OK); /* page 1 fails, page 2 ok */
    halter_nand_sim_fail_program(fx.nand, base + 3u);
    CHECK_EQ(fx_write_ecg(), HALTER_OK); /* page 3 fails -> block retired, next block */
    CHECK(fx.st.ecg_block != blk);
    CHECK_EQ(fx.st.stats.blocks_retired, 1);
    CHECK_EQ(fx_write_ecg(), HALTER_OK);

    halter_storage_recovery_t rep;
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK_EQ(fx.st.runtime_bad_count, 1);
    CHECK_EQ(fx.st.runtime_bad[0], blk);
    CHECK_EQ(rep.pages_valid, 4); /* pages in the retired block are still recovered */
    CHECK_EQ(rep.pages_invalid, 2);
    CHECK_EQ(fx_write_ecg(), HALTER_OK);
    CHECK(fx_verify_all());
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_timeout_outcomes(void)
{
    static const halter_sim_timeout_outcome_t outcomes[] = {
        HALTER_SIM_TIMEOUT_COMPLETED, HALTER_SIM_TIMEOUT_NOT_STARTED, HALTER_SIM_TIMEOUT_TORN};
    for (size_t k = 0; k < 3; k++) {
        fx_setup(5);
        fx_format();
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
        halter_nand_sim_timeout_next(fx.nand, outcomes[k]);
        CHECK_EQ(fx_write_ecg(), HALTER_OK); /* verified by read-back, retried if needed */
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
        halter_storage_recovery_t rep;
        CHECK_EQ(fx_remount(&rep), HALTER_OK);
        CHECK_EQ(rep.pages_valid, 3);
        CHECK_EQ(rep.pages_duplicate, 0);
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
        CHECK(fx_verify_all());
        CHECK_EQ(fx_violations(), 0); /* never reprogrammed a timed-out page */
        fx_teardown();
    }
}

static void test_ecc_on_readback(void)
{
    fx_setup(1);
    fx_format();
    uint32_t p = fx.st.ecg_block * fx.geo.pages_per_block + fx.st.ecg_index;
    halter_nand_sim_set_read_ecc(fx.nand, p, HALTER_NAND_ECC_CORRECTED);
    CHECK_EQ(fx_write_ecg(), HALTER_OK);
    CHECK_EQ(fx.st.stats.ecc_corrected, 1);
    halter_nand_sim_set_read_ecc(fx.nand, p + 1u, HALTER_NAND_ECC_UNCORRECTABLE);
    CHECK_EQ(fx_write_ecg(), HALTER_OK); /* p+1 consumed, written at p+2 */
    CHECK_EQ(fx.st.last_page, p + 2u);
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_storage_full_and_reserve(void)
{
    fx_setup(1);
    fx_format();
    halter_status_t s = HALTER_OK;
    uint32_t written = 0;
    while ((s = fx_write_ecg()) == HALTER_OK) {
        written++;
    }
    CHECK_EQ(s, HALTER_ERR_FULL);
    /* Recovery with the ECG region full must report full before any write fails. */
    {
        halter_storage_recovery_t r0;
        CHECK_EQ(fx_remount(&r0), HALTER_OK);
        CHECK(fx.st.ecg_full);
        CHECK_EQ(halter_storage_ecg_blocks_free(&fx.st), 0);
    }
    uint32_t ecg_blocks = fx.geo.block_count - HALTER_STORAGE_RING_BLOCKS - HALTER_STORAGE_RESERVE_BLOCKS;
    CHECK_EQ(written, ecg_blocks * fx.geo.pages_per_block);
    CHECK_EQ(halter_storage_ecg_blocks_free(&fx.st), 0);

    /* Safe stop may use the reserve. */
    uint32_t reserve_written = 0;
    while ((s = fx_write_ecg_reserve()) == HALTER_OK) {
        reserve_written++;
    }
    CHECK_EQ(s, HALTER_ERR_FULL);
    CHECK_EQ(reserve_written, HALTER_STORAGE_RESERVE_BLOCKS * fx.geo.pages_per_block);
    CHECK(fx_ecg_blocks_erased_once());
    CHECK(fx_verify_all());

    halter_storage_recovery_t rep;
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK_EQ(rep.pages_invalid, 0);
    CHECK_EQ(fx.st.page_sequence, (uint16_t)(written + reserve_written));
    CHECK_EQ(fx_write_ecg_reserve(), HALTER_ERR_FULL);
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_event_ring(void)
{
    fx_setup(1);
    fx_format();
    CHECK_EQ(halter_storage_set_recording(&fx.st, true), HALTER_OK);
    uint32_t ring_pages = HALTER_STORAGE_RING_BLOCKS * fx.geo.pages_per_block;
    uint32_t expect_seq = 0;
    for (uint32_t i = 0; i < ring_pages; i++) {
        halter_page_header_t h;
        CHECK_EQ(fx_write_event(3, &h), HALTER_OK);
        CHECK_EQ(h.first_event_sequence, expect_seq);
        expect_seq += 3u;
        CHECK_EQ(fx_write_ecg(), HALTER_OK); /* shared page sequence */
    }
    halter_page_header_t h;
    CHECK_EQ(fx_write_event(3, &h), HALTER_ERR_FULL); /* never erase while recording */
    CHECK(fx_ring_erase_count_max() == 1u);

    halter_storage_recovery_t rep;
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK_EQ(fx.st.next_event_sequence, expect_seq);

    CHECK_EQ(halter_storage_set_recording(&fx.st, false), HALTER_OK);
    CHECK_EQ(fx_write_event(2, &h), HALTER_OK); /* oldest ring block erased while stopped */
    CHECK_EQ(h.first_event_sequence, expect_seq);
    CHECK(fx_ring_erase_count_max() == 2u);
    CHECK(fx_ecg_blocks_erased_once());

    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK_EQ(fx.st.next_event_sequence, expect_seq + 2u);
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_metadata_lost_is_rebuilt(void)
{
    fx_setup(1);
    halter_nand_sim_mark_factory_bad(fx.nand, 7);
    fx_format();
    uint32_t n = fx.geo.pages_per_block * 5u + 2u;
    for (uint32_t i = 0; i < n; i++) {
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
    }
    halter_page_header_t h;
    CHECK_EQ(fx_write_event(4, &h), HALTER_OK);
    halter_kv_sim_wipe(fx.kv);

    halter_storage_recovery_t rep;
    CHECK_EQ(fx_remount(&rep), HALTER_OK);
    CHECK(rep.metadata_rebuilt);
    CHECK_EQ(rep.pages_invalid, 0);
    CHECK_EQ(fx.st.next_event_sequence, 4);
    CHECK_EQ(fx.st.page_sequence, (uint16_t)(n + 1u));
    for (uint32_t i = 0; i < 10u; i++) {
        CHECK_EQ(fx_write_ecg(), HALTER_OK);
    }
    CHECK(fx_verify_all());
    CHECK_EQ(fx_violations(), 0);
    fx_teardown();
}

static void test_geometry_mismatch_refuses_mount(void)
{
    fx_setup(1);
    fx_format();
    /* Same internal flash, different NAND geometry: must not mount or write. */
    halter_nand_geometry_t other = fx.geo;
    other.block_count = fx.geo.block_count * 2u;
    halter_nand_sim_t *n2 = halter_nand_sim_create(&other, 1);
    halter_storage_t *st2 = &fx.st2;
    CHECK_EQ(halter_storage_init(st2, halter_nand_sim_device(n2), halter_kv_sim_store(fx.kv)),
             HALTER_OK);
    halter_storage_recovery_t rep;
    CHECK_EQ(halter_storage_mount(st2, &rep), HALTER_ERR_FORMAT);
    halter_page_header_t h = fx_ecg_header(1);
    CHECK_EQ(halter_storage_write(st2, &h, fx.samples, 3u * h.sample_count, NULL, false),
             HALTER_ERR_STATE);
    CHECK_EQ(halter_nand_sim_stats(n2).programs, 0);
    halter_nand_sim_destroy(n2);
    fx_teardown();
}

int main(void)
{
    for (size_t g = 0; g < FX_GEOMETRY_COUNT; g++) {
        fx_select_geometry(g);
        printf("--- page size %u ---\n", (unsigned)fx.geo.page_size);
        RUN(test_unformatted_then_format);
        RUN(test_write_recover_continue);
        RUN(test_checkpoint_interval);
        RUN(test_factory_bad_blocks_skipped);
        RUN(test_program_failure_retries_next_page);
        RUN(test_block_retired_after_two_failures);
        RUN(test_timeout_outcomes);
        RUN(test_ecc_on_readback);
        RUN(test_storage_full_and_reserve);
        RUN(test_event_ring);
        RUN(test_metadata_lost_is_rebuilt);
        RUN(test_geometry_mismatch_refuses_mount);
    }
    return TEST_RESULT();
}
