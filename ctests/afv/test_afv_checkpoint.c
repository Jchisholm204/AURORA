/**
 * @file test_afv_checkpoint.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AFV checkpoint lifecycle correctness tests: write-mode creation,
 *        region add, sequential writes, close/open, read-mode lookups,
 *        overflow clamping, head tracking, and region listing.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AFV_INTERNAL
#include "afv/afv.h"
#include "afv/afv_checkpoint.h"

#include <CppUTest/TestHarness_c.h>

#include "afv_test_common.h"

static char *g_scratch;

TEST_GROUP_C_SETUP(checkpoint) { g_scratch = afv_test_scratch(); }

TEST_GROUP_C_TEARDOWN(checkpoint) { g_scratch = NULL; }

// Full lifecycle: create (W), add two regions, write both sequentially,
// close (persists metadata), reopen (R), locate regions, verify data.
TEST_C(checkpoint, create_write_close_read)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 1, "lifecycle", 2);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    CHECK_EQUAL_C_STRING("lifecycle", afv_checkpoint_name(ck));
    CHECK_EQUAL_C_LONG(1, afv_checkpoint_version(ck));

    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 64, "r0") == eAFV_VERIF_OK);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(1), 128, "r1") == eAFV_VERIF_OK);

    // A fully described write checkpoint verifies before close
    CHECK_C(afv_checkpoint_verify(ck) == eAFV_VERIF_OK);

    uint8_t pat0[64], pat1[128];
    afv_test_fillmem(pat0, sizeof(pat0), 1);
    afv_test_fillmem(pat1, sizeof(pat1), 2);

    // Region 0: full write advances the head to the region end, which
    // finalizes the region (head reports idle, id -1).
    CHECK_EQUAL_C_LONG(64, afv_checkpoint_write(ck, RGN_ID(0), pat0, 64));
    uint64_t head_rid = 0;
    CHECK_EQUAL_C_LONG(0, afv_checkpoint_head(ck, &head_rid));
    CHECK_C(head_rid == ((uint64_t) -1));

    // Region 1: second region continues the sequential layout
    CHECK_EQUAL_C_LONG(128, afv_checkpoint_write(ck, RGN_ID(1), pat1, 128));

    CHECK_C(afv_checkpoint_close(&ck) == eAFV_VERIF_OK);
    CHECK_C(ck == NULL);

    // Reopen read-only: regions are findable, data round-trips.
    afv_checkpoint_t *r = afv_checkpoint_open(h, 1, "lifecycle");
    CHECK_C(r != NULL);
    if (r) {
        CHECK_EQUAL_C_LONG(1, afv_checkpoint_version(r));
        CHECK_EQUAL_C_STRING("lifecycle", afv_checkpoint_name(r));

        size_t idx = 99;
        CHECK_C(afv_checkpoint_find_index(r, RGN_ID(0), 64, "r0", &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(0, idx);
        CHECK_C(afv_checkpoint_find_index(r, RGN_ID(1), 128, "r1", &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(1, idx);

        uint8_t buf[128];
        afv_test_cleanmem(buf, sizeof(buf));
        CHECK_EQUAL_C_LONG(64, afv_checkpoint_read(r, RGN_ID(0), 0, buf, 64));
        CHECK_C(afv_test_verify_pattern(buf, 64, 1) == SIZE_MAX);
        CHECK_EQUAL_C_LONG(128, afv_checkpoint_read(r, RGN_ID(1), 0, buf, 128));
        CHECK_C(afv_test_verify_pattern(buf, 128, 2) == SIZE_MAX);

        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
        CHECK_C(r == NULL);
    }
    afv_destroy_instance(&h);
}

// Creation rejects a NULL instance, a negative version, and a NULL name.
TEST_C(checkpoint, create_invalid)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_C(afv_checkpoint_create(NULL, 1, "inv", 1) == NULL);
    CHECK_C(afv_checkpoint_create(h, -1, "inv", 1) == NULL);
    CHECK_C(afv_checkpoint_create(h, 1, NULL, 1) == NULL);

    afv_destroy_instance(&h);
}

// Close refuses a checkpoint with unfilled region slots and reports exactly
// which verification bits failed; the checkpoint stays open for the caller
// to destroy.
TEST_C(checkpoint, close_unfilled_refused)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 5, "unfilled", 2);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    uint8_t pat[64];
    afv_test_fillmem(pat, sizeof(pat), 5);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 64, "r0") == eAFV_VERIF_OK);
    CHECK_EQUAL_C_LONG(64, afv_checkpoint_write(ck, RGN_ID(0), pat, 64));

    // Slot 1 was never filled: size-0 and negative-id bits both set.
    CHECK_C(afv_checkpoint_close(&ck) ==
            (eAFV_VERIF_ERR_RGN_SIZES | eAFV_VERIF_ERR_RGN_IDS));
    CHECK_C(ck != NULL); // failed close leaves the checkpoint open

    afv_checkpoint_destroy(&ck); // abandon; destroy is NULL-safe twice
    CHECK_C(ck == NULL);
    afv_destroy_instance(&h);
}

// A write larger than the region is clamped to the region size; the clamped
// return value tells the caller how much landed.
TEST_C(checkpoint, write_overflow_clamps)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 6, "wover", 1);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 16, "r0") == eAFV_VERIF_OK);

    uint8_t pat[24];
    afv_test_fillmem(pat, sizeof(pat), 3);
    CHECK_EQUAL_C_LONG(16, afv_checkpoint_write(ck, RGN_ID(0), pat, 24));

    // Region filled by the clamped write -> head idle again
    uint64_t head_rid = 0;
    CHECK_EQUAL_C_LONG(0, afv_checkpoint_head(ck, &head_rid));
    CHECK_C(head_rid == ((uint64_t) -1));

    afv_checkpoint_destroy(&ck);
    afv_destroy_instance(&h);
}

// A read extending past the region end is clamped to the region boundary.
TEST_C(checkpoint, read_overflow_clamps)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 7, "rover", 1);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    uint8_t pat[16];
    afv_test_fillmem(pat, sizeof(pat), 4);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 16, "r0") == eAFV_VERIF_OK);
    CHECK_EQUAL_C_LONG(16, afv_checkpoint_write(ck, RGN_ID(0), pat, 16));
    CHECK_C(afv_checkpoint_close(&ck) == eAFV_VERIF_OK);

    afv_checkpoint_t *r = afv_checkpoint_open(h, 7, "rover");
    CHECK_C(r != NULL);
    if (r) {
        uint8_t buf[32];
        afv_test_cleanmem(buf, sizeof(buf));

        // Read starting at offset 8 for 16 bytes: clamped to 8.
        CHECK_EQUAL_C_LONG(8, afv_checkpoint_read(r, RGN_ID(0), 8, buf, 16));
        for (size_t i = 0; i < 8; i++) {
            CHECK_C(buf[i] == MEM_PATTERN(8 + i, 4));
        }

        // Read of the whole region from offset 0.
        afv_test_cleanmem(buf, sizeof(buf));
        CHECK_EQUAL_C_LONG(16, afv_checkpoint_read(r, RGN_ID(0), 0, buf, 64));
        CHECK_C(afv_test_verify_pattern(buf, 16, 4) == SIZE_MAX);

        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
    }
    afv_destroy_instance(&h);
}

// Head tracking: offset within the active region; idle (-1 id) reports 0.
TEST_C(checkpoint, head_tracking)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 8, "head", 2);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 64, "r0") == eAFV_VERIF_OK);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(1), 64, "r1") == eAFV_VERIF_OK);

    // Fresh checkpoint: no active region
    uint64_t rid = 0;
    CHECK_EQUAL_C_LONG(0, afv_checkpoint_head(ck, &rid));
    CHECK_C(rid == ((uint64_t) -1));

    uint8_t pat[64];
    afv_test_fillmem(pat, sizeof(pat), 8);
    CHECK_EQUAL_C_LONG(30, afv_checkpoint_write(ck, RGN_ID(0), pat, 30));
    CHECK_EQUAL_C_LONG(30, afv_checkpoint_head(ck, &rid));
    CHECK_EQUAL_C_ULONG(RGN_ID(0), rid);

    // Finish region 0 -> finalized, head idle
    CHECK_EQUAL_C_LONG(34, afv_checkpoint_write(ck, RGN_ID(0), pat + 30, 34));
    CHECK_EQUAL_C_LONG(0, afv_checkpoint_head(ck, &rid));
    CHECK_C(rid == ((uint64_t) -1));

    // Move into region 1 -> head counts from its base
    CHECK_EQUAL_C_LONG(10, afv_checkpoint_write(ck, RGN_ID(1), pat, 10));
    CHECK_EQUAL_C_LONG(10, afv_checkpoint_head(ck, &rid));
    CHECK_EQUAL_C_ULONG(RGN_ID(1), rid);

    afv_checkpoint_destroy(&ck);
    afv_destroy_instance(&h);
}

// Region listing: count-only call and full copy-out (ids, sizes, flat names).
TEST_C(checkpoint, regions_lists)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 9, "lists", 2);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 64, "r0") == eAFV_VERIF_OK);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(1), 128, "r1") == eAFV_VERIF_OK);

    CHECK_EQUAL_C_LONG(2, afv_checkpoint_n_regions(ck));

    uint64_t *ids = NULL;
    size_t *sizes = NULL;
    char *names = NULL;
    CHECK_EQUAL_C_LONG(2, afv_checkpoint_regions(ck, &ids, &sizes, &names));
    CHECK_C(ids != NULL && sizes != NULL && names != NULL);
    if (ids && sizes && names) {
        CHECK_EQUAL_C_ULONG(RGN_ID(0), ids[0]);
        CHECK_EQUAL_C_ULONG(RGN_ID(1), ids[1]);
        CHECK_EQUAL_C_ULONG(64, sizes[0]);
        CHECK_EQUAL_C_ULONG(128, sizes[1]);
        CHECK_EQUAL_C_STRING("r0", names);
        CHECK_EQUAL_C_STRING("r1", names + AFV_RGN_NAME_LEN);
        // Allocated by AFV (plain allocator): freed with the same allocator
        // via the test target's CPPUTEST_USE_MALLOC_MACROS opt-out.
        free(ids);
        free(sizes);
        free(names);
    }

    CHECK_C(afv_checkpoint_regions(NULL, NULL, NULL, NULL) ==
            -(ssize_t) eAFV_VERIF_ERR_NULL);

    afv_checkpoint_destroy(&ck);
    afv_destroy_instance(&h);
}

// Read-mode lookups: exact hit, unknown id, size mismatch, name mismatch.
TEST_C(checkpoint, find_index_errors)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 10, "find", 2);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }
    uint8_t pat[64];
    afv_test_fillmem(pat, sizeof(pat), 10);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 64, "r0") == eAFV_VERIF_OK);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(1), 64, "r1") == eAFV_VERIF_OK);
    CHECK_EQUAL_C_LONG(64, afv_checkpoint_write(ck, RGN_ID(0), pat, 64));
    CHECK_EQUAL_C_LONG(64, afv_checkpoint_write(ck, RGN_ID(1), pat, 64));
    CHECK_C(afv_checkpoint_close(&ck) == eAFV_VERIF_OK);

    afv_checkpoint_t *r = afv_checkpoint_open(h, 10, "find");
    CHECK_C(r != NULL);
    if (r) {
        size_t idx = 99;
        CHECK_C(afv_checkpoint_find(r, RGN_ID(0), 64, "r0") == eAFV_VERIF_OK);
        CHECK_C(afv_checkpoint_find(r, RGN_ID(1), 0, NULL) == eAFV_VERIF_OK);
        CHECK_C(afv_checkpoint_find_index(r, 99, 64, NULL, &idx) ==
                eAFV_VERIF_ERR_RGN_IDS);
        CHECK_C(afv_checkpoint_find_index(r, RGN_ID(0), 99, NULL, &idx) ==
                eAFV_VERIF_ERR_RGN_SIZES);
        CHECK_C(afv_checkpoint_find_index(r, RGN_ID(0), 64, "nope", &idx) ==
                eAFV_VERIF_ERR_RGN_NAMES);
        CHECK_C(afv_checkpoint_find_index(NULL, 1, 1, NULL, &idx) ==
                eAFV_VERIF_ERR_NULL);
        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
    }
    afv_destroy_instance(&h);
}

// Accessors on a NULL checkpoint report, never crash.
TEST_C(checkpoint, accessors_null_safe)
{
    CHECK_C(afv_checkpoint_name(NULL) == NULL);
    CHECK_C(afv_checkpoint_version(NULL) == -(ssize_t) eAFV_VERIF_ERR_NULL);
    CHECK_C(afv_checkpoint_verify(NULL) == eAFV_VERIF_ERR_NULL);
    CHECK_C(afv_checkpoint_close(NULL) == eAFV_VERIF_ERR_NULL);
    afv_checkpoint_t *ck = NULL;
    afv_checkpoint_close(&ck); // NULL pointee: reported, no crash
    CHECK_C(ck == NULL);
    afv_checkpoint_destroy(NULL);
    afv_checkpoint_destroy(&ck);
}

// Two versions of the same name coexist; latest resolves to the newer,
// explicit versions resolve individually.
TEST_C(checkpoint, multi_version)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    uint8_t pat[16];
    afv_test_fillmem(pat, sizeof(pat), 11);

    for (int64_t v = 1; v <= 2; v++) {
        afv_checkpoint_t *ck = afv_checkpoint_create(h, v, "mv", 1);
        CHECK_C(ck != NULL);
        if (!ck) {
            continue;
        }
        CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 16, "r0") == eAFV_VERIF_OK);
        CHECK_EQUAL_C_LONG(16, afv_checkpoint_write(ck, RGN_ID(0), pat, 16));
        CHECK_C(afv_checkpoint_close(&ck) == eAFV_VERIF_OK);
    }

    afv_checkpoint_t *r = afv_checkpoint_open(h, -1, "mv");
    CHECK_C(r != NULL);
    if (r) {
        CHECK_EQUAL_C_LONG(2, afv_checkpoint_version(r));
        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
    }

    r = afv_checkpoint_open(h, 1, "mv");
    CHECK_C(r != NULL);
    if (r) {
        CHECK_EQUAL_C_LONG(1, afv_checkpoint_version(r));
        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
    }

    afv_destroy_instance(&h);
}

// A zero-region checkpoint is legal end to end: create, close, open, count.
TEST_C(checkpoint, zero_region_checkpoint)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 12, "zero", 0);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }
    CHECK_EQUAL_C_LONG(0, afv_checkpoint_n_regions(ck));
    CHECK_C(afv_checkpoint_verify(ck) == eAFV_VERIF_OK);
    CHECK_C(afv_checkpoint_close(&ck) == eAFV_VERIF_OK);

    afv_checkpoint_t *r = afv_checkpoint_open(h, 12, "zero");
    CHECK_C(r != NULL);
    if (r) {
        CHECK_EQUAL_C_LONG(0, afv_checkpoint_n_regions(r));
        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
    }
    afv_destroy_instance(&h);
}

/* ---- Bug ledger (RED): fails until the AFV bug is fixed ---- */

// RED (inherits the set_name bug): afv_checkpoint_create accepts an
// overlong name because set_name returns OK (silent truncation), and the
// .afvdat file name is built with %.*s precision 16 — a checkpoint is
// created under a truncated name instead of being rejected. Creation must
// return NULL for a name longer than AFV_CKPT_NAME_LEN - 1.
TEST_C(checkpoint, create_overlength_name_rejected)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck =
        afv_checkpoint_create(h, 1, "way_too_long_a_name", 1);
    CHECK_C(ck == NULL);

    if (ck) {
        // Today's behavior: a checkpoint exists under the truncated name.
        // Clean up; the instance is still valid here.
        afv_checkpoint_destroy(&ck);
    }
    afv_destroy_instance(&h);
}

// RED: an instance requesting error correction (with_ec=true) never gets
// it back: afv_checkpoint_create never sets pMetadata->ops.with_ec (and
// afv_metadata_create zeroes it), while afv_file_open_r reads
// pMetadata->ops.with_ec — a consumer with no producer. The read path
// always ends up with EC disabled. The flag must survive the round trip.
TEST_C(checkpoint, ec_flag_roundtrip)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, true);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 1, "ecflag", 1);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    uint8_t pat[16];
    afv_test_fillmem(pat, sizeof(pat), 21);
    CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 16, "r0") == eAFV_VERIF_OK);
    CHECK_EQUAL_C_LONG(16, afv_checkpoint_write(ck, RGN_ID(0), pat, 16));
    CHECK_C(afv_checkpoint_close(&ck) == eAFV_VERIF_OK);

    afv_checkpoint_t *r = afv_checkpoint_open(h, 1, "ecflag");
    CHECK_C(r != NULL);
    if (r) {
        CHECK_C(r->pMetadata->ops.with_ec == 1);
        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
    }
    afv_destroy_instance(&h);
}

// RED: an instance with group_id = -1 (the read wildcard) cannot round-trip
// a checkpoint. afv_write_metadata clamps group_id <= 0 to 0 in the .afvmeta
// name, but afv_file_open_w/open_r use the raw -1 (%lu prints it as
// 18446744073709551615): the data file, the metadata file, and the reopen
// lookup all disagree, so afv_checkpoint_open returns NULL for a checkpoint
// that was just written and closed successfully.
TEST_C(checkpoint, negative_group_id_roundtrip)
{
    afv_hndl *h = afv_create_instance(0, (uint64_t) -1, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 1, "ngid", 1);
    CHECK_C(ck != NULL);
    if (ck) {
        uint8_t pat[16];
        afv_test_fillmem(pat, sizeof(pat), 22);
        CHECK_C(afv_checkpoint_add(ck, RGN_ID(0), 16, "r0") ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_LONG(16, afv_checkpoint_write(ck, RGN_ID(0), pat, 16));
        CHECK_C(afv_checkpoint_close(&ck) == eAFV_VERIF_OK);
    }

    // The checkpoint just written and closed must reopen.
    afv_checkpoint_t *r = afv_checkpoint_open(h, 1, "ngid");
    CHECK_C(r != NULL);
    if (r) {
        CHECK_C(afv_checkpoint_close(&r) == eAFV_VERIF_OK);
    }
    afv_destroy_instance(&h);
}