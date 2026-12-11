/**
 * @file test_afv_persist.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AFV metadata persistence correctness tests (afv.c): write/read
 *        round-trips, latest-version lookup, file naming, rank and group
 *        filtering, and corruption rejection.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AFV_INTERNAL
#include "afv/afv.h"

#include <CppUTest/TestHarness_c.h>

#include "afv_test_common.h"

static char *g_scratch;
static afv_hndl *g_h;

TEST_GROUP_C_SETUP(persist)
{
    g_scratch = afv_test_scratch();
    g_h = NULL;
}

TEST_GROUP_C_TEARDOWN(persist)
{
    afv_destroy_instance(&g_h);
    g_scratch = NULL;
}

// Build a fully valid 2-region metadata block (all slots filled, so it
// passes verification). NULL on failure.
static afv_metadata_t *make_meta(const char *name, int64_t version,
                                 uint64_t rank)
{
    afv_metadata_t *pm = afv_metadata_create(2);
    if (!pm) {
        return NULL;
    }
    if (afv_metadata_set_name(pm, name) != eAFV_VERIF_OK ||
        afv_metadata_set_version(pm, version) != eAFV_VERIF_OK) {
        afv_metadata_destroy(&pm);
        return NULL;
    }
    pm->rank = rank;
    if (afv_metadata_add_region(pm, "r0", RGN_ID(0), 64) != eAFV_VERIF_OK ||
        afv_metadata_add_region(pm, "r1", RGN_ID(1), 128) != eAFV_VERIF_OK) {
        afv_metadata_destroy(&pm);
        return NULL;
    }
    return pm;
}

// Write then read back by version+name: every stored field survives.
TEST_C(persist, write_read_roundtrip)
{
    g_h = afv_create_instance(3, 0, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (!g_h) {
        return;
    }

    afv_metadata_t *pm = make_meta("rt", 4, 3);
    CHECK_C(pm != NULL);
    if (!pm) {
        return;
    }

    CHECK_C(afv_write_metadata(g_h, pm) == eAFV_VERIF_OK);

    const afv_metadata_t *back = afv_read_metadata(g_h, 4, "rt");
    CHECK_C(back != NULL);
    if (back) {
        CHECK_EQUAL_C_LONG(4, back->version);
        CHECK_EQUAL_C_STRING("rt", back->chkpt_name);
        CHECK_EQUAL_C_ULONG(2, back->n_regions);
        CHECK_EQUAL_C_ULONG(3, back->rank);
        CHECK_EQUAL_C_ULONG(RGN_ID(0), back->region_ids[0]);
        CHECK_EQUAL_C_ULONG(64, back->region_sizes[0]);
        CHECK_EQUAL_C_STRING("r0", back->region_names[0]);
        CHECK_EQUAL_C_ULONG(RGN_ID(1), back->region_ids[1]);
        CHECK_EQUAL_C_ULONG(128, back->region_sizes[1]);
        CHECK_EQUAL_C_STRING("r1", back->region_names[1]);
        // Documented destroy pattern for the const handle
        afv_metadata_destroy((afv_metadata_t **) &back);
        CHECK_C(back == NULL);
    }
    afv_metadata_destroy(&pm);
}

// Version -1 resolves to the newest version written for that name.
TEST_C(persist, read_latest)
{
    g_h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (!g_h) {
        return;
    }

    afv_metadata_t *v3 = make_meta("rl", 3, 0);
    afv_metadata_t *v7 = make_meta("rl", 7, 0);
    CHECK_C(v3 != NULL && v7 != NULL);
    if (!v3 || !v7) {
        afv_metadata_destroy(&v3);
        afv_metadata_destroy(&v7);
        return;
    }
    CHECK_C(afv_write_metadata(g_h, v3) == eAFV_VERIF_OK);
    CHECK_C(afv_write_metadata(g_h, v7) == eAFV_VERIF_OK);
    afv_metadata_destroy(&v3);
    afv_metadata_destroy(&v7);

    const afv_metadata_t *back = afv_read_metadata(g_h, -1, "rl");
    CHECK_C(back != NULL);
    if (back) {
        CHECK_EQUAL_C_LONG(7, back->version);
        afv_metadata_destroy((afv_metadata_t **) &back);
    }
    // Explicit version still resolves
    back = afv_read_metadata(g_h, 3, "rl");
    CHECK_C(back != NULL);
    if (back) {
        CHECK_EQUAL_C_LONG(3, back->version);
        afv_metadata_destroy((afv_metadata_t **) &back);
    }
}

// Unknown version or name resolves to NULL, never garbage.
TEST_C(persist, read_missing)
{
    g_h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (!g_h) {
        return;
    }

    afv_metadata_t *pm = make_meta("w", 1, 0);
    CHECK_C(pm != NULL);
    if (!pm) {
        return;
    }
    CHECK_C(afv_write_metadata(g_h, pm) == eAFV_VERIF_OK);
    afv_metadata_destroy(&pm);

    CHECK_C(afv_read_metadata(g_h, 99, "w") == NULL);
    CHECK_C(afv_read_metadata(g_h, -1, "never-written") == NULL);
    CHECK_C(afv_read_metadata(g_h, 1, "never-written") == NULL);
    CHECK_C(afv_read_metadata(NULL, 1, "w") == NULL);
}

// Write rejects NULL arguments and metadata that fails verification.
TEST_C(persist, write_invalid)
{
    g_h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (!g_h) {
        return;
    }

    afv_metadata_t *pm = make_meta("wi", 1, 0);
    CHECK_C(pm != NULL);
    if (!pm) {
        return;
    }

    CHECK_C(afv_write_metadata(NULL, pm) == eAFV_VERIF_ERR_NULL);
    CHECK_C(afv_write_metadata(g_h, NULL) == eAFV_VERIF_ERR_NULL);

    // Unset version (-1) fails verification
    afv_metadata_t *noversion = afv_metadata_create(1);
    CHECK_C(noversion != NULL);
    if (noversion) {
        CHECK_C(afv_metadata_add_region(noversion, "r", 2, 8) ==
                eAFV_VERIF_OK);
        CHECK_C(afv_write_metadata(g_h, noversion) == eAFV_VERIF_ERR_VERSION);
        afv_metadata_destroy(&noversion);
    }

    // Unfilled slot fails verification with both region bits
    afv_metadata_t *unfilled = afv_metadata_create(1);
    CHECK_C(unfilled != NULL);
    if (unfilled) {
        CHECK_C(afv_metadata_set_name(unfilled, "uf") == eAFV_VERIF_OK);
        CHECK_C(afv_metadata_set_version(unfilled, 2) == eAFV_VERIF_OK);
        CHECK_C(afv_write_metadata(g_h, unfilled) ==
                (eAFV_VERIF_ERR_RGN_SIZES | eAFV_VERIF_ERR_RGN_IDS));
        afv_metadata_destroy(&unfilled);
    }
    afv_metadata_destroy(&pm);
}

// The metadata file lands at the documented name:
// <name>-<version>-<rank>-<gid>.afvmeta inside the persistent path.
TEST_C(persist, filename_layout)
{
    g_h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (!g_h) {
        return;
    }

    afv_metadata_t *pm = make_meta("fl", 4, 0);
    CHECK_C(pm != NULL);
    if (!pm) {
        return;
    }
    CHECK_C(afv_write_metadata(g_h, pm) == eAFV_VERIF_OK);
    afv_metadata_destroy(&pm);

    char path[PATH_MAX];
    int n = afv_test_meta_path(path, sizeof(path), g_scratch, "fl", 4, 0, 0);
    CHECK_C(n > 0 && (size_t) n < sizeof(path));
    struct stat st;
    CHECK_C(stat(path, &st) == 0);
    CHECK_C(st.st_size > 0);
}

// A different rank does not see another rank's metadata (filename encodes
// the rank; latest-version lookup filters on it too).
TEST_C(persist, rank_isolation)
{
    afv_hndl *writer = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(writer != NULL);
    if (!writer) {
        return;
    }
    afv_metadata_t *pm = make_meta("ri", 1, 0);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_write_metadata(writer, pm) == eAFV_VERIF_OK);
        afv_metadata_destroy(&pm);
    }
    afv_destroy_instance(&writer);

    afv_hndl *reader = afv_create_instance(1, 0, 1, g_scratch, false);
    CHECK_C(reader != NULL);
    if (reader) {
        CHECK_C(afv_read_metadata(reader, 1, "ri") == NULL);
        CHECK_C(afv_read_metadata(reader, -1, "ri") == NULL);
        afv_destroy_instance(&reader);
    }
}

// Corrupting the on-disk key makes the read fail verification -> NULL.
TEST_C(persist, corrupt_metadata)
{
    g_h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (!g_h) {
        return;
    }

    afv_metadata_t *pm = make_meta("cm", 1, 0);
    CHECK_C(pm != NULL);
    if (!pm) {
        return;
    }
    CHECK_C(afv_write_metadata(g_h, pm) == eAFV_VERIF_OK);
    afv_metadata_destroy(&pm);

    char path[PATH_MAX];
    int n = afv_test_meta_path(path, sizeof(path), g_scratch, "cm", 1, 0, 0);
    CHECK_C(n > 0 && (size_t) n < sizeof(path));

    // Corrupt only the verification key (bytes 8..15), leaving the size
    // field intact: the read path must reject it cleanly with NULL.
    // (Corrupting the size field instead is a known AFV bug with no red
    // test — see "Known untested bug" in docs/agent/ctest.md.)
    FILE *f = fopen(path, "r+");
    CHECK_C(f != NULL);
    if (f) {
        uint64_t zero_key = 0;
        (void) fseek(f, 8, SEEK_SET);
        size_t w = fwrite(&zero_key, 1, sizeof(zero_key), f);
        CHECK_EQUAL_C_ULONG(sizeof(zero_key), w);
        (void) fclose(f);
    }

    CHECK_C(afv_read_metadata(g_h, 1, "cm") == NULL);
}

// A group_id < 0 instance is the read wildcard: it finds metadata written
// under any positive group id (latest-version lookup).
TEST_C(persist, group_wildcard_read)
{
    afv_hndl *writer = afv_create_instance(0, 5, 1, g_scratch, false);
    CHECK_C(writer != NULL);
    if (!writer) {
        return;
    }
    afv_metadata_t *pm = make_meta("gw", 2, 0);
    CHECK_C(pm != NULL);
    if (pm) {
        CHECK_C(afv_write_metadata(writer, pm) == eAFV_VERIF_OK);
        afv_metadata_destroy(&pm);
    }
    afv_destroy_instance(&writer);

    g_h = afv_create_instance(0, (uint64_t) -1, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (g_h) {
        const afv_metadata_t *back = afv_read_metadata(g_h, -1, "gw");
        CHECK_C(back != NULL);
        if (back) {
            CHECK_EQUAL_C_LONG(2, back->version);
            afv_metadata_destroy((afv_metadata_t **) &back);
        }
    }
}

/* ---- Bug ledger (RED): fails until the AFV bug is fixed ---- */

// RED: _afv_get_latest_version parses file names with
// sscanf("%[^-]-%lu-%lu-%lu.afvmeta"); %[^-] stops at the first dash, so a
// checkpoint name containing a dash never matches and the latest-version
// lookup (-1) returns NULL. Dashes are legal in names (set_name accepts any
// string up to 15 chars). Explicit-version lookups build the name directly
// and still work — only the scan is broken.
TEST_C(persist, read_latest_dashed_name)
{
    g_h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(g_h != NULL);
    if (!g_h) {
        return;
    }

    afv_metadata_t *pm = make_meta("my-ckpt", 3, 0);
    CHECK_C(pm != NULL);
    if (!pm) {
        return;
    }
    CHECK_C(afv_write_metadata(g_h, pm) == eAFV_VERIF_OK);
    afv_metadata_destroy(&pm);

    // Pinpoints the failure: the explicit-version read works today...
    const afv_metadata_t *back = afv_read_metadata(g_h, 3, "my-ckpt");
    CHECK_C(back != NULL);
    if (back) {
        afv_metadata_destroy((afv_metadata_t **) &back);
    }

    // ...but the latest-version lookup cannot see the dashed name.
    CHECK_C(afv_read_metadata(g_h, -1, "my-ckpt") != NULL);
}