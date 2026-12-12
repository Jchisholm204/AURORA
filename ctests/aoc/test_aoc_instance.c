/**
 * @file test_aoc_instance.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC instance lifecycle correctness tests (aoc_init.c, aoc.c):
 *        creation validation, compiled defaults, client clamping, ARE
 *        access rules, network attach round-trip, destruction guards.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

// Complete types needed: client-array construction and corruption injection.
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

    const aoc_connection_t *c0 = aoc_connection_create_ip("10.0.0.1", 9000);
    const aoc_connection_t *c1 = aoc_connection_create_ip("10.0.0.2", 9001);
    if (!c0 || !c1) {
        aoc_connection_destroy(&c0);
        aoc_connection_destroy(&c1);
        return NULL;
    }
    // create_instance takes a contiguous array; create hands out objects
    aoc_connection_t clients[2];
    clients[0] = *c0;
    clients[1] = *c1;
    aoc_connection_destroy(&c0);
    aoc_connection_destroy(&c1);

    return aoc_create_instance(7, 3, 4, ckpt_path, 15, 5, true, false, NULL,
                               ckpt_path, eAOC_LOG_LEVEL_WARN,
                               eAOC_LOG_LEVEL_ERROR, clients, 2,
                               eAOC_CKPTSTRAT_INCREMENTAL, eAOC_MEMSTRAT_POOL,
                               eAOC_RESTORESTRAT_REMOTE);
}

// Core lifecycle: a valid configuration yields a handle carrying every
// requested field; destroy frees it and NULLs the caller's pointer.
TEST_C(instance, create_destroy)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    const aoc_connection_t *c0 = aoc_connection_create_ip("10.0.0.1", 9000);
    const aoc_connection_t *c1 = aoc_connection_create_ip("10.0.0.2", 9001);
    CHECK_C(c0 != NULL);
    CHECK_C(c1 != NULL);
    if (!c0 || !c1) {
        aoc_connection_destroy(&c0);
        aoc_connection_destroy(&c1);
        return;
    }
    // create_instance takes a contiguous array; create hands out objects
    aoc_connection_t clients[2];
    clients[0] = *c0;
    clients[1] = *c1;
    aoc_connection_destroy(&c0);
    aoc_connection_destroy(&c1);

    aoc_hndl *h = aoc_create_instance(
        7, 3, 4, ckpt_path, 15, 5, true, false, NULL, ckpt_path,
        eAOC_LOG_LEVEL_WARN, eAOC_LOG_LEVEL_ERROR, clients, 2,
        eAOC_CKPTSTRAT_INCREMENTAL, eAOC_MEMSTRAT_POOL,
        eAOC_RESTORESTRAT_REMOTE);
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
    const aoc_connection_t *got_clients = aoc_get_logging_clients(h);
    CHECK_C(got_clients != NULL);
    if (got_clients) {
        CHECK_EQUAL_C_STRING("10.0.0.1",
                             aoc_connection_get_ip(&got_clients[0]));
        CHECK_EQUAL_C_UINT(9000, aoc_connection_get_port(&got_clients[0]));
        CHECK_EQUAL_C_STRING("10.0.0.2",
                             aoc_connection_get_ip(&got_clients[1]));
        CHECK_EQUAL_C_UINT(9001, aoc_connection_get_port(&got_clients[1]));
    }

    char *log_dir = NULL;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_log_file_dir(h, &log_dir));
    CHECK_C(log_dir != NULL);

    aoc_destroy_instance(&h);
    CHECK_C(h == NULL);
}

// Invalid parameters are rejected, never dereferenced.
TEST_C(instance, create_invalid_params_rejected)
{
    // NULL persistent path
    CHECK_C(aoc_create_instance(0, 0, 1, NULL, 0, 0, false, true, NULL, NULL,
                                eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET,
                                NULL, 0, eAOC_CKPTSTRAT_NULL,
                                eAOC_MEMSTRAT_NULL,
                                eAOC_RESTORESTRAT_NULL) == NULL);

    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    // Client count with no list behind it
    CHECK_C(aoc_create_instance(0, 0, 1, ckpt_path, 0, 0, false, true, NULL,
                                NULL, eAOC_LOG_LEVEL_UNSET,
                                eAOC_LOG_LEVEL_UNSET, NULL, 3,
                                eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL,
                                eAOC_RESTORESTRAT_NULL) == NULL);

    // Group size below 1: a group always holds at least its rank
    CHECK_C(aoc_create_instance(0, 0, 0, ckpt_path, 0, 0, false, true, NULL,
                                NULL, eAOC_LOG_LEVEL_UNSET,
                                eAOC_LOG_LEVEL_UNSET, NULL, 0,
                                eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL,
                                eAOC_RESTORESTRAT_NULL) == NULL);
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
        0, 0, 1, ckpt_path, -1, -1, false, true, NULL, NULL,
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

// A watchdog interval of 0 turns the watchdog off: it is stored as-is and
// never replaced by the compiled default.
TEST_C(instance, watchdog_zero_disables)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    aoc_hndl *h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, -1, false, true, NULL, NULL,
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

// A client list larger than AOC_MAX_CLIENTS is clamped (with a warning),
// never overflowed into the block.
TEST_C(instance, clients_clamp)
{
    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);

    static aoc_connection_t clients[AOC_MAX_CLIENTS + 44];
    memset(clients, 0, sizeof(clients));

    aoc_hndl *h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, 0, false, true, NULL, NULL,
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
        0, 0, 1, ckpt_path, 0, 0, false, true, NULL, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    if (h) {
        CHECK_C(aoc_get_are(h) == NULL);
        aoc_destroy_instance(&h);
    }

    const aoc_connection_t *are =
        aoc_connection_create_ip("192.168.0.50", 8080);
    CHECK_C(are != NULL);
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
    // The instance copies the connection contents; release the original.
    aoc_connection_destroy(&are);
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
            // Whatever src carries, dst must carry
            CHECK_EQUAL_C_ULONG(aoc_get_rank(src), aoc_get_rank(dst));
            CHECK_EQUAL_C_ULONG(aoc_get_group_id(src),
                                aoc_get_group_id(dst));
            CHECK_EQUAL_C_ULONG(aoc_get_group_size(src),
                                aoc_get_group_size(dst));

            CHECK_EQUAL_C_INT(aoc_get_watchdog_interval(src),
                              aoc_get_watchdog_interval(dst));
            CHECK_EQUAL_C_INT(aoc_get_watchdog_retries(src),
                              aoc_get_watchdog_retries(dst));

            CHECK_EQUAL_C_BOOL(aoc_get_auto_launch(src),
                               aoc_get_auto_launch(dst));
            CHECK_EQUAL_C_BOOL(aoc_get_auto_discovery(src),
                               aoc_get_auto_discovery(dst));

            const char *pp_src = aoc_get_persistent_path(src);
            const char *pp_dst = aoc_get_persistent_path(dst);
            CHECK_C(pp_src != NULL);
            CHECK_C(pp_dst != NULL);
            if (pp_src && pp_dst) {
                CHECK_EQUAL_C_STRING(pp_src, pp_dst);
            }

            eAOC_ckptstrat ckpt_src, ckpt_dst;
            CHECK_EQUAL_C_INT(aoc_get_checkpoint_strategy(src, &ckpt_src),
                              aoc_get_checkpoint_strategy(dst, &ckpt_dst));
            CHECK_EQUAL_C_INT(ckpt_src, ckpt_dst);
            eAOC_memstrat mem_src, mem_dst;
            CHECK_EQUAL_C_INT(aoc_get_memory_strategy(src, &mem_src),
                              aoc_get_memory_strategy(dst, &mem_dst));
            CHECK_EQUAL_C_INT(mem_src, mem_dst);
            eAOC_restorestrat restore_src, restore_dst;
            CHECK_EQUAL_C_INT(aoc_get_restore_strategy(src, &restore_src),
                              aoc_get_restore_strategy(dst, &restore_dst));
            CHECK_EQUAL_C_INT(restore_src, restore_dst);

            eAOC_log_level print_src, print_dst;
            CHECK_EQUAL_C_INT(aoc_get_print_level(src, &print_src),
                              aoc_get_print_level(dst, &print_dst));
            CHECK_EQUAL_C_INT(print_src, print_dst);
            eAOC_log_level file_src, file_dst;
            CHECK_EQUAL_C_INT(aoc_get_file_level(src, &file_src),
                              aoc_get_file_level(dst, &file_dst));
            CHECK_EQUAL_C_INT(file_src, file_dst);

            CHECK_EQUAL_C_UINT(aoc_get_logging_clients_size(src),
                               aoc_get_logging_clients_size(dst));
            const aoc_connection_t *sc = aoc_get_logging_clients(src);
            const aoc_connection_t *dc = aoc_get_logging_clients(dst);
            CHECK_C(sc != NULL);
            CHECK_C(dc != NULL);
            if (sc && dc) {
                size_t n = aoc_get_logging_clients_size(src);
                for (size_t i = 0; i < n; i++) {
                    CHECK_EQUAL_C_STRING(aoc_connection_get_ip(&sc[i]),
                                         aoc_connection_get_ip(&dc[i]));
                    CHECK_EQUAL_C_UINT(aoc_connection_get_port(&sc[i]),
                                       aoc_connection_get_port(&dc[i]));
                }
            }

            char *dir_src = NULL;
            char *dir_dst = NULL;
            CHECK_EQUAL_C_INT(aoc_get_log_file_dir(src, &dir_src),
                              aoc_get_log_file_dir(dst, &dir_dst));
            CHECK_C(dir_src != NULL);
            CHECK_C(dir_dst != NULL);
            if (dir_src && dir_dst) {
                CHECK_EQUAL_C_STRING(dir_src, dir_dst);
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

    char ckpt_path[512];
    (void) snprintf(ckpt_path, sizeof(ckpt_path), "%s/checkpoints",
                    g_scratch);
    h = aoc_create_instance(
        0, 0, 1, ckpt_path, 0, 0, false, true, NULL, NULL,
        eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, NULL, 0,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    CHECK_C(h != NULL);
    aoc_destroy_instance(&h);
    CHECK_C(h == NULL);
}