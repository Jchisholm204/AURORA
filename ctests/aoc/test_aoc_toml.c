/**
 * @file test_aoc_toml.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC TOML-loading correctness tests (aoc_toml.c): full configuration
 *        from the spec example, minimal-file defaults, missing/invalid
 *        files, and hostname-based logger resolution.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "aoc/aoc.h"

#include <CppUTest/TestHarness_c.h>

#include "aoc_test_common.h"

#include <stdio.h>
#include <string.h>

static char *g_scratch;

TEST_GROUP_C_SETUP(toml) { g_scratch = aoc_test_scratch(); }

TEST_GROUP_C_TEARDOWN(toml) { g_scratch = NULL; }

// Write `content` to "<scratch>/<name>", returning the full path (static
// buffer) or NULL on failure.
static char *aoc_test_write_toml(const char *name, const char *content) {
    static char path[512];
    (void) snprintf(path, sizeof(path), "%s/%s", g_scratch, name);

    FILE *f = fopen(path, "w");
    if (!f) {
        return NULL;
    }
    if (fputs(content, f) == EOF) {
        fclose(f);
        return NULL;
    }
    if (fclose(f) != 0) {
        return NULL;
    }
    return path;
}

// Every option from the spec example, all values verified round-trip.
TEST_C(toml, load_full)
{
    char content[4096];
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "checksum = false\n"
                    "\n"
                    "[remote_engine]\n"
                    "auto_launch = false\n"
                    "auto_discovery = false\n"
                    "hostname = \"localhost\"\n"
                    "port = 8080\n"
                    "watchdog_interval = 15\n"
                    "watchdog_retries = 3\n"
                    "\n"
                    "[[external_logger]]\n"
                    "hostname = \"localhost\"\n"
                    "port = 9000\n"
                    "\n"
                    "[[external_logger]]\n"
                    "ip = \"127.0.0.1\"\n"
                    "port = 9001\n"
                    "\n"
                    "[strategies]\n"
                    "checkpointing = \"incremental\"\n"
                    "memory = \"pool\"\n"
                    "restore = \"remote\"\n"
                    "\n"
                    "[logging]\n"
                    "print_level = \"debug\"\n"
                    "file_level = \"error\"\n"
                    "log_directory = \"%s/logs\"\n",
                    g_scratch, g_scratch);

    char *toml_path = aoc_test_write_toml("full.toml", content);
    CHECK_C(toml_path != NULL);

    aoc_hndl *h = toml_path ? aoc_load_instance(toml_path, 7, 3, 4) : NULL;
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_EQUAL_C_ULONG(7, aoc_get_rank(h));
    CHECK_EQUAL_C_ULONG(3, aoc_get_group_id(h));
    CHECK_EQUAL_C_ULONG(4, aoc_get_group_size(h));

    const char *pp = aoc_get_persistent_path(h);
    CHECK_C(pp != NULL);
    if (pp) {
        CHECK_C(strstr(pp, g_scratch) == pp);
    }

    CHECK_EQUAL_C_INT(15, aoc_get_watchdog_interval(h));
    CHECK_EQUAL_C_INT(3, aoc_get_watchdog_retries(h));
    CHECK_EQUAL_C_BOOL(false, aoc_get_auto_launch(h));
    CHECK_EQUAL_C_BOOL(false, aoc_get_auto_discovery(h));

    const aoc_connection_t *are = aoc_get_are(h);
    CHECK_C(are != NULL);
    if (are) {
        CHECK_EQUAL_C_STRING("localhost", aoc_connection_get_hostname(are));
        CHECK_EQUAL_C_STRING("127.0.0.1", aoc_connection_get_ip(are));
        CHECK_EQUAL_C_UINT(8080, aoc_connection_get_port(are));
    }

    CHECK_EQUAL_C_UINT(2, aoc_get_logging_clients_size(h));
    const aoc_connection_t *clients = aoc_get_logging_clients(h);
    CHECK_C(clients != NULL);
    if (clients) {
        CHECK_EQUAL_C_STRING("localhost",
                             aoc_connection_get_hostname(&clients[0]));
        CHECK_EQUAL_C_STRING("127.0.0.1", aoc_connection_get_ip(&clients[0]));
        CHECK_EQUAL_C_UINT(9000, aoc_connection_get_port(&clients[0]));
        CHECK_EQUAL_C_STRING("127.0.0.1", aoc_connection_get_ip(&clients[1]));
        CHECK_EQUAL_C_UINT(9001, aoc_connection_get_port(&clients[1]));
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
    CHECK_EQUAL_C_INT(eAOC_LOG_LEVEL_DEBUG, lvl);
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_file_level(h, &lvl));
    CHECK_EQUAL_C_INT(eAOC_LOG_LEVEL_ERROR, lvl);

    char *log_dir = NULL;
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_log_file_dir(h, &log_dir));
    CHECK_C(log_dir != NULL);

    aoc_destroy_instance(&h);
}

// A file with only the required persistent_path: everything else resolves
// to compiled defaults (auto-discovery on, watchdog 10/2, FULL/ALL/LOCAL,
// INFO levels, no loggers).
TEST_C(toml, load_minimal_defaults)
{
    char content[1024];
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n",
                    g_scratch);

    char *toml_path = aoc_test_write_toml("minimal.toml", content);
    CHECK_C(toml_path != NULL);

    aoc_hndl *h = toml_path ? aoc_load_instance(toml_path, 0, 0, 1) : NULL;
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_EQUAL_C_INT(AOC_WATCHDOG_INTERVAL_DEFAULT,
                      aoc_get_watchdog_interval(h));
    CHECK_EQUAL_C_INT(AOC_WATCHDOG_RETRIES_DEFAULT,
                      aoc_get_watchdog_retries(h));
    CHECK_EQUAL_C_BOOL(false, aoc_get_auto_launch(h));
    CHECK_EQUAL_C_BOOL(true, aoc_get_auto_discovery(h));
    CHECK_C(aoc_get_are(h) == NULL);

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

    CHECK_EQUAL_C_UINT(0, aoc_get_logging_clients_size(h));
    CHECK_C(aoc_get_logging_clients(h) == NULL);

    char *log_dir = (char *) 1; // poison
    CHECK_EQUAL_C_INT(eAOC_OK, aoc_get_log_file_dir(h, &log_dir));
    CHECK_C(log_dir == NULL);

    aoc_destroy_instance(&h);
}

// An explicit watchdog_interval = 0 turns the watchdog off; omitting the key
// keeps the compiled default (load_minimal_defaults).
TEST_C(toml, load_watchdog_zero)
{
    char content[1024];
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[remote_engine]\n"
                    "watchdog_interval = 0\n",
                    g_scratch);

    char *toml_path = aoc_test_write_toml("watchdog_zero.toml", content);
    CHECK_C(toml_path != NULL);

    aoc_hndl *h = toml_path ? aoc_load_instance(toml_path, 0, 0, 1) : NULL;
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    CHECK_EQUAL_C_INT(0, aoc_get_watchdog_interval(h));

    aoc_destroy_instance(&h);
}

// A path that does not exist is rejected, never crashes.
TEST_C(toml, load_missing_file)
{
    char missing[512];
    (void) snprintf(missing, sizeof(missing), "%s/no-such-file.toml",
                    g_scratch);

    CHECK_C(aoc_load_instance(missing, 0, 0, 1) == NULL);
    CHECK_C(aoc_load_instance(NULL, 0, 0, 1) == NULL);
}

// Unparseable TOML and a file missing the required persistent_path are both
// rejected.
TEST_C(toml, load_bad_toml)
{
    char *bad = aoc_test_write_toml(
        "bad.toml", "this is not = valid toml [[[\n");
    CHECK_C(bad != NULL);
    CHECK_C(bad ? aoc_load_instance(bad, 0, 0, 1) == NULL : 0);

    char *nopath =
        aoc_test_write_toml("nopath.toml", "[remote_engine]\nport = 1\n");
    CHECK_C(nopath != NULL);
    CHECK_C(nopath ? aoc_load_instance(nopath, 0, 0, 1) == NULL : 0);
}

// A known key configured with the wrong type is a hard error, not a silent
// fallback to the default: required key, optional scalars, strategies, and
// keys inside a logger entry all reject the load.
TEST_C(toml, load_wrong_type_rejected)
{
    char content[1024];

    // Required key with the wrong type
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = 42\n");
    char *bad = aoc_test_write_toml("badtype_pp.toml", content);
    CHECK_C(bad != NULL);
    CHECK_C(bad ? aoc_load_instance(bad, 0, 0, 1) == NULL : 0);

    // Optional int key with a string value
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[remote_engine]\n"
                    "watchdog_interval = \"ten\"\n",
                    g_scratch);
    bad = aoc_test_write_toml("badtype_wd.toml", content);
    CHECK_C(bad != NULL);
    CHECK_C(bad ? aoc_load_instance(bad, 0, 0, 1) == NULL : 0);

    // Optional bool key with an int value
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[remote_engine]\n"
                    "auto_launch = 1\n",
                    g_scratch);
    bad = aoc_test_write_toml("badtype_al.toml", content);
    CHECK_C(bad != NULL);
    CHECK_C(bad ? aoc_load_instance(bad, 0, 0, 1) == NULL : 0);

    // Strategy key with the wrong type
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[strategies]\n"
                    "checkpointing = 1\n",
                    g_scratch);
    bad = aoc_test_write_toml("badtype_strat.toml", content);
    CHECK_C(bad != NULL);
    CHECK_C(bad ? aoc_load_instance(bad, 0, 0, 1) == NULL : 0);

    // Wrong-typed key inside a logger entry
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[[external_logger]]\n"
                    "ip = \"127.0.0.1\"\n"
                    "port = \"9000\"\n",
                    g_scratch);
    bad = aoc_test_write_toml("badtype_logger.toml", content);
    CHECK_C(bad != NULL);
    CHECK_C(bad ? aoc_load_instance(bad, 0, 0, 1) == NULL : 0);
}

// A logger list longer than AOC_MAX_CLIENTS is clamped (with a warning),
// never overflowed into the block.
TEST_C(toml, load_too_many_loggers)
{
    char path[512];
    (void) snprintf(path, sizeof(path), "%s/many.toml", g_scratch);

    FILE *f = fopen(path, "w");
    CHECK_C(f != NULL);
    if (f) {
        (void) fprintf(f,
                       "[checkpointing]\n"
                       "persistent_path = \"%s/ckpts\"\n\n",
                       g_scratch);
        for (size_t i = 0; i < (size_t) AOC_MAX_CLIENTS + 1; i++) {
            (void) fprintf(f,
                           "[[external_logger]]\n"
                           "ip = \"127.0.0.1\"\n"
                           "port = 9000\n\n");
        }
        CHECK_EQUAL_C_INT(0, fclose(f));
    }

    aoc_hndl *h = aoc_load_instance(path, 0, 0, 1);
    CHECK_C(h != NULL);
    if (h) {
        CHECK_EQUAL_C_UINT(AOC_MAX_CLIENTS,
                           aoc_get_logging_clients_size(h));
        const aoc_connection_t *clients = aoc_get_logging_clients(h);
        CHECK_C(clients != NULL);
        if (clients) {
            CHECK_EQUAL_C_STRING(
                "127.0.0.1",
                aoc_connection_get_ip(&clients[AOC_MAX_CLIENTS - 1]));
        }
        aoc_destroy_instance(&h);
    }
}

// Loggers (and the ARE) configured by hostname resolve through the system
// lookup: "localhost" becomes 127.0.0.1.
TEST_C(toml, load_hostname_logger)
{
    char content[1024];
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[remote_engine]\n"
                    "hostname = \"localhost\"\n"
                    "port = 7000\n"
                    "\n"
                    "[[external_logger]]\n"
                    "hostname = \"localhost\"\n"
                    "port = 9000\n",
                    g_scratch);

    char *toml_path = aoc_test_write_toml("hostlogger.toml", content);
    CHECK_C(toml_path != NULL);

    aoc_hndl *h = toml_path ? aoc_load_instance(toml_path, 0, 0, 1) : NULL;
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    const aoc_connection_t *are = aoc_get_are(h);
    CHECK_C(are != NULL);
    if (are) {
        CHECK_EQUAL_C_STRING("localhost", aoc_connection_get_hostname(are));
        CHECK_EQUAL_C_STRING("127.0.0.1", aoc_connection_get_ip(are));
        CHECK_EQUAL_C_UINT(7000, aoc_connection_get_port(are));
    }

    CHECK_EQUAL_C_UINT(1, aoc_get_logging_clients_size(h));
    const aoc_connection_t *clients = aoc_get_logging_clients(h);
    CHECK_C(clients != NULL);
    if (clients) {
        CHECK_EQUAL_C_STRING("127.0.0.1", aoc_connection_get_ip(&clients[0]));
        CHECK_EQUAL_C_UINT(9000, aoc_connection_get_port(&clients[0]));
    }

    aoc_destroy_instance(&h);
}

// An explicit ARE hostname that fails to resolve falls back to auto
// discovery when enabled (the default, ARE left unconfigured), and fails
// the load outright when discovery is disabled.
TEST_C(toml, load_hostname_fallback)
{
    char content[1024];
    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[remote_engine]\n"
                    "hostname = \"aurora-nonexistent-host.invalid\"\n"
                    "port = 7000\n",
                    g_scratch);

    char *toml_path = aoc_test_write_toml("fallback_on.toml", content);
    CHECK_C(toml_path != NULL);

    aoc_hndl *h = toml_path ? aoc_load_instance(toml_path, 0, 0, 1) : NULL;
    CHECK_C(h != NULL);
    if (h) {
        // Fell back: no engine configured, discovery stays enabled
        CHECK_C(aoc_get_are(h) == NULL);
        CHECK_EQUAL_C_BOOL(true, aoc_get_auto_discovery(h));
        aoc_destroy_instance(&h);
    }

    (void) snprintf(content, sizeof(content),
                    "[checkpointing]\n"
                    "persistent_path = \"%s/ckpts\"\n"
                    "\n"
                    "[remote_engine]\n"
                    "auto_discovery = false\n"
                    "hostname = \"aurora-nonexistent-host.invalid\"\n"
                    "port = 7000\n",
                    g_scratch);

    toml_path = aoc_test_write_toml("fallback_off.toml", content);
    CHECK_C(toml_path != NULL);
    CHECK_C(toml_path ? aoc_load_instance(toml_path, 0, 0, 1) == NULL : 0);
}