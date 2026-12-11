/**
 * @file test_afv_instance.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AFV instance lifecycle correctness tests (afv.c): creation
 *        validation, stored configuration, rank access, destruction guards.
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

TEST_GROUP_C_SETUP(instance) { g_scratch = afv_test_scratch(); }

TEST_GROUP_C_TEARDOWN(instance) { g_scratch = NULL; }

// Core lifecycle: a valid path yields a handle carrying the requested
// configuration; destroy frees it and NULLs the caller's pointer.
TEST_C(instance, create_destroy)
{
    afv_hndl *h = afv_create_instance(7, 3, 4, g_scratch, true);
    CHECK_C(h != NULL);
    if (h) {
        CHECK_EQUAL_C_ULONG(7, h->rank);
        CHECK_EQUAL_C_LONG(3, h->group_id);
        CHECK_EQUAL_C_LONG(4, h->group_size);
        CHECK_C(h->use_error_correction);
        CHECK_EQUAL_C_ULONG(0, atomic_load(&h->reference_counter));
        // persistent_path must be a copy of the caller's string
        CHECK_EQUAL_C_STRING(g_scratch, h->persistent_path);
        CHECK_EQUAL_C_ULONG(7, afv_get_rank(h));
        afv_destroy_instance(&h);
        CHECK_C(h == NULL);
    }
}

// Trust boundary: NULL path is rejected, never dereferenced.
TEST_C(instance, create_null_path)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, NULL, false);
    CHECK_C(h == NULL);
}

// AFV fatally rejects (logs + returns NULL) a persistent path that does not
// exist; it never creates directories.
TEST_C(instance, create_missing_dir)
{
    char missing[PATH_MAX];
    int n = snprintf(missing, sizeof(missing), "%s/no-such-dir", g_scratch);
    CHECK_C(n > 0 && (size_t) n < sizeof(missing));
    afv_hndl *h = afv_create_instance(0, 0, 1, missing, false);
    CHECK_C(h == NULL);
}

// get_rank reflects the instance; NULL handle is a safe zero.
TEST_C(instance, get_rank)
{
    afv_hndl *h = afv_create_instance(42, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (h) {
        CHECK_EQUAL_C_ULONG(42, afv_get_rank(h));
        afv_destroy_instance(&h);
    }
    CHECK_EQUAL_C_ULONG(0, afv_get_rank(NULL));
}

// Destruction guards: NULL pointer-to-pointer and already-NULL handles are
// no-ops, not crashes.
TEST_C(instance, destroy_null_safe)
{
    afv_destroy_instance(NULL);
    afv_hndl *h = NULL;
    afv_destroy_instance(&h);
    CHECK_C(h == NULL);
}

/* ---- Bug ledger (RED): fails until the AFV bug is fixed ---- */

// RED: afv_destroy_instance logs "AFV closed with open references" when the
// reference counter is nonzero, then frees the handle anyway. An instance
// with an open checkpoint must survive destruction (*ppHndl left untouched)
// so the caller can close the checkpoint (decrementing the counter) and
// retry. Today the handle is freed and ck->pAFV dangles.
TEST_C(instance, destroy_with_open_checkpoint_keeps_handle)
{
    afv_hndl *h = afv_create_instance(0, 0, 1, g_scratch, false);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    afv_checkpoint_t *ck = afv_checkpoint_create(h, 1, "refcount", 1);
    CHECK_C(ck != NULL);
    if (!ck) {
        afv_destroy_instance(&h);
        return;
    }

    afv_destroy_instance(&h);
    CHECK_C(h != NULL); // open references: must not free

    // Cleanup only when the handle survived (fixed behavior). With today's
    // behavior h is NULL and ck->pAFV dangles — touching ck would be a
    // use-after-free, so skip it (the leak cannot fail a C run).
    if (h) {
        afv_checkpoint_destroy(&ck); // decrements the reference counter
        afv_destroy_instance(&h);
        CHECK_C(h == NULL);
    }
}