/**
 * @file test_afv_metadata.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AFV in-memory metadata correctness tests (afv_metadata.c):
 *        creation, sizing, setters, region add/lookup, verification,
 *        and checkpoint matching.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AFV_INTERNAL
#include "afv/afv.h"
#include "afv/afv_metadata.h"

#include <CppUTest/TestHarness_c.h>

#include "afv_test_common.h"

// Creation initializes the fixed fields; with n_regions > 0 the slots start
// unfilled (ids -1, sizes 0), which verification reports until every slot is
// filled. create(0) verifies clean immediately.
TEST_C(metadata, create_fields)
{
    afv_metadata_t *pm0 = afv_metadata_create(0);
    CHECK_C(pm0 != NULL);
    if (pm0) {
        CHECK_EQUAL_C_ULONG(0, pm0->n_regions);
        CHECK_EQUAL_C_LONG(-1, pm0->version);
        CHECK_C(pm0->metadata_key == AFV_METADATA_VERIF_KEY);
        CHECK_EQUAL_C_ULONG(afv_metadata_size(0), pm0->metadata_size);
        // Fresh metadata has no version yet; verify gates on version >= 0
        // (write_metadata relies on this gate), so ERR_VERSION only.
        CHECK_C(afv_metadata_verify(pm0) == eAFV_VERIF_ERR_VERSION);
        afv_metadata_destroy(&pm0);
        CHECK_C(pm0 == NULL);
    }

    afv_metadata_t *pm3 = afv_metadata_create(3);
    CHECK_C(pm3 != NULL);
    if (pm3) {
        CHECK_EQUAL_C_ULONG(3, pm3->n_regions);
        CHECK_EQUAL_C_LONG(-1, pm3->version);
        for (size_t i = 0; i < 3; i++) {
            CHECK_C(pm3->region_ids[i] == ((uint64_t) -1));
            CHECK_EQUAL_C_ULONG(0, pm3->region_sizes[i]);
        }
        // Unfilled slots and unset version: three error bits, nothing else
        eAFV_verif st = afv_metadata_verify(pm3);
        CHECK_C(st == (eAFV_VERIF_ERR_VERSION | eAFV_VERIF_ERR_RGN_SIZES |
                       eAFV_VERIF_ERR_RGN_IDS));
        // Fill every slot and set a version -> verification passes
        for (size_t i = 0; i < 3; i++) {
            eAFV_verif a = afv_metadata_add_region(pm3, "fill", RGN_ID(i),
                                                   64 * (i + 1));
            CHECK_C(a == eAFV_VERIF_OK);
        }
        CHECK_C(afv_metadata_set_version(pm3, 0) == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_verify(pm3) == eAFV_VERIF_OK);
        afv_metadata_destroy(&pm3);
    }
}

// Sizing is consistent between the pure calculator and a created block;
// NULL guards return 0/NULL instead of crashing.
TEST_C(metadata, size_consistency)
{
    const size_t sizes[] = {0, 1, 4};
    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        size_t n = sizes[s];
        afv_metadata_t *pm = afv_metadata_create(n);
        CHECK_C(pm != NULL);
        if (pm) {
            CHECK_EQUAL_C_ULONG(afv_metadata_size(n),
                                afv_metadata_ptr_size(pm));
            afv_metadata_destroy(&pm);
        }
    }
    CHECK_EQUAL_C_ULONG(0, afv_metadata_ptr_size(NULL));
    CHECK_C(afv_metadata_ptr_init(NULL) == NULL);
}

// Version setter: 0 is a legal version, negatives are rejected, NULL is
// reported (not dereferenced).
TEST_C(metadata, set_version)
{
    afv_metadata_t *pm = afv_metadata_create(1);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_set_version(pm, 0) == eAFV_VERIF_OK);
        CHECK_EQUAL_C_LONG(0, pm->version);
        CHECK_C(afv_metadata_set_version(pm, 5) == eAFV_VERIF_OK);
        CHECK_EQUAL_C_LONG(5, pm->version);
        CHECK_C(afv_metadata_set_version(pm, -1) == eAFV_VERIF_ERR_VERSION);
        CHECK_EQUAL_C_LONG(5, pm->version); // unchanged after rejection
        CHECK_C(afv_metadata_set_version(NULL, 5) == eAFV_VERIF_ERR_NULL);
        afv_metadata_destroy(&pm);
    }
}

// Name setter: names that fit are stored; the 16-byte boundary is rejected;
// NULL clears the field and reports.
TEST_C(metadata, set_name)
{
    afv_metadata_t *pm = afv_metadata_create(0);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_set_name(pm, "abcdefghijklmno") ==
                eAFV_VERIF_OK); // 15 chars fit (16th byte is NUL)
        CHECK_EQUAL_C_STRING("abcdefghijklmno", pm->chkpt_name);

        CHECK_C(afv_metadata_set_name(pm, "abcdefghijklmnop") ==
                eAFV_VERIF_ERR_SIZE); // exactly 16: rejected

        CHECK_C(afv_metadata_set_name(pm, "ck") == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_set_name(pm, NULL) ==
                (eAFV_VERIF_ERR_NULL | eAFV_VERIF_ERR_SIZE));
        // NULL cleared the field
        CHECK_EQUAL_C_CHAR('\0', pm->chkpt_name[0]);

        CHECK_C(afv_metadata_set_name(NULL, "ck") == eAFV_VERIF_ERR_NULL);
        afv_metadata_destroy(&pm);
    }
}

// Region add stores id/size/name in the next free slot and is findable.
TEST_C(metadata, add_region_ok)
{
    afv_metadata_t *pm = afv_metadata_create(3);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_add_region(pm, "r0", RGN_ID(0), 10) ==
                eAFV_VERIF_OK);
        CHECK_C(afv_metadata_add_region(pm, "r1", RGN_ID(1), 20) ==
                eAFV_VERIF_OK);

        size_t idx = 99;
        CHECK_C(afv_metadata_get_region(pm, NULL, RGN_ID(0), 10, &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(0, idx);
        CHECK_EQUAL_C_ULONG(RGN_ID(0), pm->region_ids[0]);
        CHECK_EQUAL_C_ULONG(10, pm->region_sizes[0]);
        CHECK_EQUAL_C_STRING("r0", pm->region_names[0]);

        CHECK_C(afv_metadata_get_region(pm, NULL, RGN_ID(1), 20, &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(1, idx);
        afv_metadata_destroy(&pm);
    }
}

// Region add rejects zero sizes, the reserved id (uint64_t)-1, and NULL
// metadata.
TEST_C(metadata, add_region_invalid)
{
    afv_metadata_t *pm = afv_metadata_create(1);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_add_region(pm, "r", RGN_ID(0), 0) ==
                eAFV_VERIF_ERR_RGN_SIZES);
        CHECK_C(afv_metadata_add_region(pm, "r", (uint64_t) -1, 8) ==
                eAFV_VERIF_ERR_RGN_IDS);
        CHECK_C(afv_metadata_add_region(NULL, "r", RGN_ID(0), 8) ==
                eAFV_VERIF_ERR_NULL);
        afv_metadata_destroy(&pm);
    }
}

// Capacity: no more regions than declared at creation.
TEST_C(metadata, add_region_capacity)
{
    afv_metadata_t *pm = afv_metadata_create(2);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_add_region(pm, "r0", RGN_ID(0), 8) ==
                eAFV_VERIF_OK);
        CHECK_C(afv_metadata_add_region(pm, "r1", RGN_ID(1), 8) ==
                eAFV_VERIF_OK);
        CHECK_C(afv_metadata_add_region(pm, "r2", RGN_ID(2), 8) ==
                eAFV_VERIF_ERR_SIZE);
        afv_metadata_destroy(&pm);
    }
}

// Duplicate ids overwrite the existing slot (documented behavior).
TEST_C(metadata, add_region_duplicate)
{
    afv_metadata_t *pm = afv_metadata_create(2);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_add_region(pm, "a", 4, 10) == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_add_region(pm, "b", 4, 20) == eAFV_VERIF_OK);

        size_t idx = 99;
        CHECK_C(afv_metadata_get_region(pm, NULL, 4, 20, &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(0, idx); // still slot 0, overwritten
        CHECK_EQUAL_C_STRING("b", pm->region_names[0]);
        // The old size is gone
        CHECK_C(afv_metadata_get_region(pm, NULL, 4, 10, &idx) ==
                eAFV_VERIF_ERR_RGN_SIZES);
        // The second slot is still free
        CHECK_C(afv_metadata_add_region(pm, "c", 6, 8) == eAFV_VERIF_OK);
        idx = 99;
        CHECK_C(afv_metadata_get_region(pm, NULL, 6, 8, &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(1, idx);
        afv_metadata_destroy(&pm);
    }
}

// Region lookup: by id, wildcard size, size mismatch, not-found, and the
// name filter (match and mismatch).
TEST_C(metadata, get_region_lookup)
{
    afv_metadata_t *pm = afv_metadata_create(2);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_add_region(pm, "r0", 2, 10) == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_add_region(pm, "r1", 4, 20) == eAFV_VERIF_OK);

        size_t idx = 99;
        // Exact id + size
        CHECK_C(afv_metadata_get_region(pm, NULL, 4, 20, &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(1, idx);
        // Wildcard size (0) matches any
        CHECK_C(afv_metadata_get_region(pm, NULL, 2, 0, &idx) ==
                eAFV_VERIF_OK);
        CHECK_EQUAL_C_ULONG(0, idx);
        // Id matches, size does not
        CHECK_C(afv_metadata_get_region(pm, NULL, 2, 99, &idx) ==
                eAFV_VERIF_ERR_RGN_SIZES);
        // Id absent
        CHECK_C(afv_metadata_get_region(pm, NULL, 99, 10, &idx) ==
                eAFV_VERIF_ERR_RGN_IDS);
        // Name mismatch on an otherwise exact hit
        CHECK_C(afv_metadata_get_region(pm, "wrong", 4, 20, &idx) ==
                eAFV_VERIF_ERR_RGN_NAMES);
        // Name match
        CHECK_C(afv_metadata_get_region(pm, "r1", 4, 20, &idx) ==
                eAFV_VERIF_OK);

        CHECK_C(afv_metadata_get_region(NULL, NULL, 1, 1, &idx) ==
                eAFV_VERIF_ERR_NULL);
        afv_metadata_destroy(&pm);
    }
}

// Verification rejects each corruption class with its own error bit.
TEST_C(metadata, verify_rejects)
{
    // Bad key
    afv_metadata_t *pm = afv_metadata_create(1);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_add_region(pm, "r", 2, 8) == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_set_version(pm, 1) == eAFV_VERIF_OK);

        uint64_t saved_key = pm->metadata_key;
        pm->metadata_key = 0xDEADBEEF;
        CHECK_C(afv_metadata_verify(pm) == eAFV_VERIF_ERR_KEY);
        pm->metadata_key = saved_key;

        size_t saved_size = pm->metadata_size;
        pm->metadata_size = saved_size + 1;
        CHECK_C(afv_metadata_verify(pm) == eAFV_VERIF_ERR_SIZE);
        pm->metadata_size = saved_size;

        int64_t saved_version = pm->version;
        pm->version = -1;
        CHECK_C(afv_metadata_verify(pm) == eAFV_VERIF_ERR_VERSION);
        pm->version = saved_version;

        size_t saved_rsize = pm->region_sizes[0];
        pm->region_sizes[0] = 0;
        CHECK_C(afv_metadata_verify(pm) == eAFV_VERIF_ERR_RGN_SIZES);
        pm->region_sizes[0] = saved_rsize;

        uint64_t saved_rid = pm->region_ids[0];
        pm->region_ids[0] = (uint64_t) -1;
        CHECK_C(afv_metadata_verify(pm) == eAFV_VERIF_ERR_RGN_IDS);
        pm->region_ids[0] = saved_rid;

        // Restored: verifies clean again
        CHECK_C(afv_metadata_verify(pm) == eAFV_VERIF_OK);
        afv_metadata_destroy(&pm);
    }
    CHECK_C(afv_metadata_verify(NULL) == eAFV_VERIF_ERR_NULL);
}

// Check matches version/name/region-count; n_regions 0 is a wildcard and a
// negative version is always rejected.
TEST_C(metadata, check_match)
{
    afv_metadata_t *pm = afv_metadata_create(2);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_add_region(pm, "r0", 2, 8) == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_add_region(pm, "r1", 4, 8) == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_set_name(pm, "ck") == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_set_version(pm, 5) == eAFV_VERIF_OK);

        CHECK_C(afv_metadata_check(pm, 5, "ck", 2) == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_check(pm, 5, "ck", 0) == eAFV_VERIF_OK); // wildcard
        CHECK_C(afv_metadata_check(pm, 5, NULL, 2) == eAFV_VERIF_OK); // no name
        CHECK_C(afv_metadata_check(pm, 5, "ck", 3) == eAFV_VERIF_ERR_SIZE);
        CHECK_C(afv_metadata_check(pm, 6, "ck", 2) == eAFV_VERIF_ERR_VERSION);
        CHECK_C(afv_metadata_check(pm, -1, "ck", 2) == eAFV_VERIF_ERR_VERSION);
        CHECK_C(afv_metadata_check(pm, 5, "xx", 2) == eAFV_VERIF_ERR_NAME);

        CHECK_C(afv_metadata_check(NULL, 5, "ck", 2) == eAFV_VERIF_ERR_NULL);
        afv_metadata_destroy(&pm);
    }
}

/* ---- Bug ledger (RED): fails until the AFV bug is fixed ---- */

// RED: set_name rejects only names of exactly AFV_CKPT_NAME_LEN. snprintf
// returns the number of characters that WOULD have been written, so a
// 19-char name returns 19 and `bytes_written == AFV_CKPT_NAME_LEN` is
// false: the name is silently accepted and truncated to 15 chars. The
// check must be `bytes_written >= AFV_CKPT_NAME_LEN`.
TEST_C(metadata, set_name_overlength_rejected)
{
    afv_metadata_t *pm = afv_metadata_create(0);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_metadata_set_name(pm, "way_too_long_a_name") ==
                eAFV_VERIF_ERR_SIZE);
        afv_metadata_destroy(&pm);
    }
}