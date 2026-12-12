/**
 * @file test_aoc_instance.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC instance lifecycle correctness tests (aoc_init.c, aoc.c):
 *        creation validation, compiled defaults, client clamping, ARE
 *        access rules, network attach round-trip, destruction guards.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AOC_INTERNAL
#include "aoc/aoc.h"

#include <CppUTest/TestHarness_c.h>

#include "aoc_test_common.h"

#include <stdio.h>
#include <string.h>

static char *g_scratch;

TEST_GROUP_C_SETUP(instance) { g_scratch = aoc_test_scratch(); }

TEST_GROUP_C_TEARDOWN(instance) { g_scratch = NULL; }

// Build a fully configured instance for round-trip and field checks.
static aoc_hndl *aoc_test_make_full(void) {
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    aoc_connection_t clients[2];
    memset(&clients, 0, sizeof(clients));
    (void) snprintf(clients[0].ip, sizeof(clients[0].ip), "10.0.0.1");
    clients[0].port = 9000;
    (void) snprintf(clients[1].ip, sizeof(clients[1].ip), "10.0.0.2");
    clients[1].port = 9001;

    return aoc_create_instance(7, 3, 4, ckpt_path, 15, 5, true, false,
                               (aoc_connection_t) {0}, ckpt_path,
                               eAOC_LOG_LEVEL_WARN, eAOC_LOG_LEVEL_ERROR,
                               clients, 2, eAOC_CKPTSTRAT_INCREMENTAL,
                               eAOC_MEMSTRAT_POOL, eAOC_RESTORESTRAT_REMOTE);
}

// Core lifecycle: a valid configuration yields a handle carrying every
// requested field; destroy frees it and NULLs the caller's pointer.
TEST_C(instance, create_destroy)
{
    aoc_hndl *h = aoc_test_make_full();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_EQUAL_C_ULONG(7, aoc_get_rank(h));
    CHECK_EQUAL_C_ULONG(3, aoc_get_group_id(h));
    CHECK_EQUAL_C_ULONG(4, aoc_get_group_size(h));
    CHECK_EQUAL_C_INT(15, aoc_get_watchdog_interval(h));
    CHECK_EQUAL_C_INT(5, aoc_get_watchdog_retries(h));
    CHECK_EQUAL_C_BOOL(true, aoc_get_auto_launch(h));
    CHECK_EQUAL_C_BOOL(false, aoc_get_auto_discovery(h));

    const char *pp = aoc_get_persistent_path(h);
    CHECK_C(pp != NULL);
    if (pp) {
        // Must be a copy of the caller's string, inside the instance block
        CHECK_C(strstr(pp, g_scratch) == pp);
    }

    eAOC_ckptstrat ckpt;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_checkpoint_strategy(h, &ckpt));
    CHECK_EQUAL_C_INT(eAOC_CKPTSTRAT_INCREMENTAL, ckpt);
    eAOC_memstrat mem;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_memory_strategy(h, &mem));
    CHECK_EQUAL_C_INT(eAOC_MEMSTRAT_POOL, mem);
    eAOC_restorestrat restore;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_restore_strategy(h, &restore));
    CHECK_EQUAL_C_INT(eAOC_RESTORESTRAT_REMOTE, restore);

    eAOC_log_level lvl;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_print_level(h, &lvl));
    CHECK_EQUAL_C_INT(eAOC_LOG_LEVEL_WARN, lvl);
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_file_level(h, &lvl));
    CHECK_EQUAL_C_INT(eAOC_LOG_LEVEL_ERROR, lvl);

    CHECK_EQUAL_C_UINT(2, aoc_get_logging_clients_size(h));
    const aoc_connection_t *clients = aoc_get_logging_clients(h);
    CHECK_C(clients != NULL);
    if (clients) {
        CHECK_EQUAL_C_STRING("10.0.0.1", aoc_connection_get_ip(&clients[0]));
        CHECK_EQUAL_C_UINT(9000, aoc_connection_get_port(&clients[0]));
        CHECK_EQUAL_C_STRING("10.0.0.2", aoc_connection_get_ip(&clients[1]));
        CHECK_EQUAL_C_UINT(9001, aoc_connection_get_port(&clients[1]));
    }

    char *log_dir = NULL;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_log_file_dir(h, &log_dir));
    CHECK_C(log_dir != NULL);

    aoc_destroy_instance(&h);
    CHECK_C(h == NULL);
}

// Trust boundary: NULL persistent path is rejected, never dereferenced.
TEST_C(instance, create_null_path)
{
    aoc_hndl *h =
        aoc_create_instance(0, 0, 1, NULL, 0, 0, false, true,
                            (aoc_connection_t) {0}, NULL,
                            eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
                            eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL,
                            eAOC_RESTORESTRAT_NULL);
    CHECK_C(h == NULL);
}

// A client count with no list behind it is rejected, never read.
TEST_C(instance, create_null_clients)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    aoc_hndl *h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, 0, false, true, (aoc_connection_t) {0}, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 3,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h == NULL);
}

// A group size below 1 is rejected: a group always holds at least its rank.
TEST_C(instance, create_zero_group_size)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    aoc_hndl *h = aoc_create_instance(
        0, 0, 0, ckpt_path, 0, 0, false, true, (aoc_connection_t) {0}, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h == NULL);
}

// Omitted options resolve to compiled defaults: watchdog 10s/2 retries,
// strategies FULL/ALL/LOCAL (reported with eAOC_WARN_DEFAULT), log levels
// INFO.
TEST_C(instance, defaults)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    aoc_hndl *h = aoc_create_instance(
        0, 0, 1, ckpt_path, -1, -1, false, true, (aoc_connection_t) {0}, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_EQUAL_C_INT(AOC_WATCHDOG_INTERVAL_DEFAULT,
                      aoc_get_watchdog_interval(h));
    CHECK_EQUAL_C_INT(AOC_WATCHDOG_RETRIES_DEFAULT,
                      aoc_get_watchdog_retries(h));

    eAOC_ckptstrat ckpt;
    CHECK_EQUAL_C_INT(eAOC_WARN_DEFAULT,
                      aoc_get_checkpoint_strategy(h, &ckpt));
    CHECK_EQUAL_C_INT(eAOC_CKPTSTRAT_FULL, ckpt);
    eAOC_memstrat mem;
    CHECK_EQUAL_C_INT(eAOC_WARN_DEFAULT, aoc_get_memory_strategy(h, &mem));
    CHECK_EQUAL_C_INT(eAOC_MEMSTRAT_ALL, mem);
    eAOC_restorestrat restore;
    CHECK_EQUAL_C_INT(eAOC_WARN_DEFAULT,
                      aoc_get_restore_strategy(h, &restore));
    CHECK_EQUAL_C_INT(eAOC_RESTORESTRAT_LOCAL, restore);

    eAOC_log_level lvl;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_print_level(h, &lvl));
    CHECK_EQUAL_C_INT(eAOC_LOG_LEVEL_DEFAULT, lvl);
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_file_level(h, &lvl));
    CHECK_EQUAL_C_INT(eAOC_LOG_LEVEL_DEFAULT, lvl);

    char *log_dir = (char *) 1; // poison
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_log_file_dir(h, &log_dir));
    CHECK_C(log_dir == NULL);

    CHECK_EQUAL_C_UINT(0, aoc_get_logging_clients_size(h));
    CHECK_C(aoc_get_logging_clients(h) == NULL);

    aoc_destroy_instance(&h);
}

// A client list larger than AOC_MAX_CLIENTS is clamped (with a warning),
// never overflowed into the block.
// A watchdog interval of 0 turns the watchdog off: it is stored as-is and
// never replaced by the compiled default.
TEST_C(instance, watchdog_zero_disables)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    aoc_hndl *h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, -1, false, true, (aoc_connection_t) {0}, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_EQUAL_C_INT(0, aoc_get_watchdog_interval(h));
    CHECK_EQUAL_C_INT(AOC_WATCHDOG_RETRIES_DEFAULT,
                      aoc_get_watchdog_retries(h));

    aoc_destroy_instance(&h);
}

TEST_C(instance, clients_clamp)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    static aoc_connection_t clients[AOC_MAX_CLIENTS + 44];
    memset(clients, 0, sizeof(clients));

    aoc_hndl *h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, 0, false, true, (aoc_connection_t) {0}, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, clients,
        AOC_MAX_CLIENTS + 44, eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL,
        eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_EQUAL_C_UINT(AOC_MAX_CLIENTS, aoc_get_logging_clients_size(h));

    aoc_destroy_instance(&h);
}

// No configured ARE connection (auto-discovery): the getter returns NULL.
// With a configured connection it returns the embedded object.
TEST_C(instance, are_auto_discover_null)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    aoc_hndl *h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, 0, false, true, (aoc_connection_t) {0}, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    if (h) {
        CHECK_C(aoc_get_are(h) == NULL);
        aoc_destroy_instance(&h);
    }

    aoc_connection_t are = {0};
    (void) snprintf(are.ip, sizeof(are.ip), "192.168.0.50");
    are.port = 8080;
    h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, 0, false, false, are, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    if (h) {
        const aoc_connection_t *got = aoc_get_are(h);
        CHECK_C(got != NULL);
        if (got) {
            CHECK_EQUAL_C_STRING("192.168.0.50",
                                 aoc_connection_get_ip(got));
            CHECK_EQUAL_C_UINT(8080, aoc_connection_get_port(got));
        }
        aoc_destroy_instance(&h);
    }
}

// Network transfer simulation: copy the exact block size, re-materialize
// pointers with aoc_ptr_init, and verify every field survives.
TEST_C(instance, attach_roundtrip)
{
    aoc_hndl *src = aoc_test_make_full();
    CHECK_C(src != NULL);
    if (!src) {
        return;
    }

    size_t size = aoc_instance_size(src);
    CHECK_C(size >= sizeof(void *));

    uint8_t *buf = calloc(1, size);
    CHECK_C(buf != NULL);
    if (buf) {
        memcpy(buf, src, size);

        aoc_hndl *dst = aoc_ptr_init(buf, size);
        CHECK_C(dst != NULL);
        if (dst) {
            CHECK_EQUAL_C_ULONG(7, aoc_get_rank(dst));
            CHECK_EQUAL_C_ULONG(3, aoc_get_group_id(dst));
            CHECK_EQUAL_C_ULONG(4, aoc_get_group_size(dst));

            const char *pp = aoc_get_persistent_path(dst);
            CHECK_C(pp != NULL);
            if (pp) {
                CHECK_EQUAL_C_STRING(aoc_get_persistent_path(src), pp);
            }

            CHECK_EQUAL_C_UINT(2, aoc_get_logging_clients_size(dst));
            const aoc_connection_t *clients =
                aoc_get_logging_clients(dst);
            CHECK_C(clients != NULL);
            if (clients) {
                CHECK_EQUAL_C_STRING("10.0.0.1",
                                     aoc_connection_get_ip(&clients[0]));
                CHECK_EQUAL_C_UINT(9001,
                                   aoc_connection_get_port(&clients[1]));
            }

            char *log_dir = NULL;
            CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_log_file_dir(dst, &log_dir));
            CHECK_C(log_dir != NULL);
            if (log_dir) {
                CHECK_EQUAL_C_STRING(aoc_get_persistent_path(src), log_dir);
            }
        }
        free(buf);
    }

    aoc_destroy_instance(&src);
}

// A truncated or corrupted block (sender died mid-transfer, or offsets point
// inside the block) is rejected instead of materializing bad pointers.
TEST_C(instance, attach_truncated_rejected)
{
    aoc_hndl *src = aoc_test_make_full();
    CHECK_C(src != NULL);
    if (!src) {
        return;
    }

    size_t size = aoc_instance_size(src);
    uint8_t *buf = calloc(1, size);
    CHECK_C(buf != NULL);
    if (buf) {
        memcpy(buf, src, size);
        // One byte short: the trailing string loses its NUL terminator
        CHECK_C(aoc_ptr_init(buf, size - 1) == NULL);
        // A size that fits the header but truncates mid-block is rejected
        // (the block always carries 2 log clients, so any size below the
        // full block must fail)
        CHECK_C(aoc_ptr_init(buf, size / 2) == NULL);
        // Zeroed string offset: rejected instead of pointing at the header
        ((aoc_hndl *) buf)->persistent_path_offset = 0;
        CHECK_C(aoc_ptr_init(buf, size) == NULL);
        // Offset inside the struct header: rejected, not materialized
        memcpy(buf, src, size);
        ((aoc_hndl *) buf)->persistent_path_offset = 1;
        CHECK_C(aoc_ptr_init(buf, size) == NULL);
        // log_file_dir offset overlapping the persistent string: rejected
        memcpy(buf, src, size);
        ((aoc_hndl *) buf)->log_file_dir_offset = 1;
        CHECK_C(aoc_ptr_init(buf, size) == NULL);
        free(buf);
    }

    aoc_destroy_instance(&src);
}

// Destruction guards: NULL handle pointer and NULL-operand calls are
// no-ops; destroying NULLs the caller's pointer.
TEST_C(instance, destroy_null_safe)
{
    aoc_destroy_instance(NULL);

    aoc_hndl *h = NULL;
    aoc_destroy_instance(&h);
    CHECK_C(h == NULL);

    CHECK_EQUAL_C_UINT(0, aoc_instance_size(NULL));
    CHECK_C(aoc_ptr_init(NULL, 0) == NULL);
    uint8_t dummy = 0;
    // Too-small buffers are rejected before any pointer is materialized
    CHECK_C(aoc_ptr_init(&dummy, 0) == NULL);
    CHECK_C(aoc_ptr_init(&dummy, 4) == NULL);

    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);
    h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, 0, false, true, (aoc_connection_t) {0}, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    aoc_destroy_instance(&h);
    CHECK_C(h == NULL);
}