/**
 * @file test_fiw_config.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief FIW launch configuration correctness tests: required and
 *        optional argument parsing, defaults, invalid values, and
 *        destroy semantics.
 * @version 0.2
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#include "fiw/fiw.h"

#include <CppUTest/TestHarness_c.h>

#include <assert.h>

TEST_GROUP_C_SETUP(config) { }
TEST_GROUP_C_TEARDOWN(config) { }

/* The five required universal arguments, in launch order */
static const char *_req_args[] = {
    "--origin=AUL",
    "--event=checkpoint_start",
    "--id=7",
    "--group=3",
    "--crashpid=4242",
};
#define N_REQ ((int) (sizeof(_req_args) / sizeof(_req_args[0])))

/**
 * @brief Parse prog + args; caller frees the config with fiw_config_destroy
 */
static fiw_config_t *_parse(char **args, int n_args) {
    /* argv holds the program name plus the arguments */
    assert(n_args >= 0 && n_args <= N_REQ + 8 - 1);
    char *argv[N_REQ + 8];
    int argc = 0;
    argv[argc++] = "crash_this_node_test";
    for (int i = 0; i < n_args; i++) {
        argv[argc++] = args[i];
    }
    return fiw_config_create(&argc, argv);
}

/**
 * @brief Parse the required arguments only, plus up to 3 extras
 */
static fiw_config_t *_parse_with(char **extras, int n_extras) {
    /* args holds the required set plus the extras */
    assert(n_extras >= 0 && n_extras <= 3);
    char *args[N_REQ + 3];
    for (int i = 0; i < N_REQ; i++) {
        args[i] = (char *) _req_args[i];
    }
    for (int i = 0; i < n_extras; i++) {
        args[N_REQ + i] = extras[i];
    }
    return _parse(args, N_REQ + n_extras);
}

TEST_C(config, required_parsed) {
    fiw_config_t *pConfig = _parse_with(NULL, 0);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_AUL, (int) pConfig->origin);
    CHECK_EQUAL_C_INT(eAEL_EVENT_CHECKPOINT_START, (int) pConfig->event);
    CHECK_EQUAL_C_INT(7, (int) pConfig->payload_id);
    CHECK_EQUAL_C_INT(3, (int) pConfig->group_id);
    CHECK_EQUAL_C_INT(4242, (int) pConfig->crash_pid);
    fiw_config_destroy(&pConfig);
}

TEST_C(config, arguments_in_any_order) {
    /* The same arguments with the optional one first and the required
     * ones reversed: parsing must not depend on argument order */
    char *args[1 + N_REQ] = {"--instant"};
    for (int i = 0; i < N_REQ; i++) {
        args[1 + i] = (char *) _req_args[N_REQ - 1 - i];
    }
    fiw_config_t *pConfig = _parse(args, 1 + N_REQ);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_AUL, (int) pConfig->origin);
    CHECK_EQUAL_C_INT(eAEL_EVENT_CHECKPOINT_START, (int) pConfig->event);
    CHECK_EQUAL_C_INT(7, (int) pConfig->payload_id);
    CHECK_EQUAL_C_INT(3, (int) pConfig->group_id);
    CHECK_EQUAL_C_INT(4242, (int) pConfig->crash_pid);
    CHECK_C(pConfig->instant);
    fiw_config_destroy(&pConfig);
}

TEST_C(config, defaults_applied) {
    fiw_config_t *pConfig = _parse_with(NULL, 0);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_EQUAL_C_INT(8821, (int) pConfig->port);
    CHECK_EQUAL_C_INT(100, (int) pConfig->poll_ms);
    CHECK_EQUAL_C_INT(-1, (int) pConfig->timeout_ms);
    CHECK_C(!(pConfig->instant));
    CHECK_C(pConfig->pAelTargets == NULL);
    CHECK_EQUAL_C_INT(0, (int) pConfig->nAelTargets);
    fiw_config_destroy(&pConfig);
}

TEST_C(config, missing_required_returns_null) {
    /* Drop each required argument in turn; every one is mandatory */
    for (int skip = 0; skip < N_REQ; skip++) {
        char *args[N_REQ];
        int n = 0;
        for (int i = 0; i < N_REQ; i++) {
            if (i != skip) {
                args[n++] = (char *) _req_args[i];
            }
        }
        CHECK_C(_parse(args, n) == NULL);
    }
}

TEST_C(config, invalid_required_values) {
    /* Each bad value reuses a required key, so appending it to the valid
     * required set still exercises the parse-failure path (a valid value
     * for the key is present, so NULL can only come from the bad one) */
    static const char *bad[] = {
        "--origin=BOGUS",
        "--event=nope",
        "--id=abc",
        "--id=",
        "--group=-5",
        "--group=abc",
        "--crashpid=0",
        "--crashpid=-1",
        "--crashpid=abc",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        char *extras[1] = {(char *) bad[i]};
        CHECK_C(_parse_with(extras, 1) == NULL);
    }
}

TEST_C(config, invalid_optional_values) {
    static const char *bad[] = {
        "--port=0",
        "--port=65536",
        "--port=abc",
        "--poll=-5",
        "--timeout=abc",
        "--ael=nope",
        "--ael=1.2.3",
        "--ael=1.2.3.4:0",
        "--ael=1.2.3.4:99999",
        "--bogus=1",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        char *extras[1] = {(char *) bad[i]};
        CHECK_C(_parse_with(extras, 1) == NULL);
    }
}

TEST_C(config, negative_id_means_latest) {
    char *extras[1] = {"--id=-1"};
    fiw_config_t *pConfig = _parse_with(extras, 1);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_EQUAL_C_INT(-1, (int) pConfig->payload_id);
    fiw_config_destroy(&pConfig);
}

TEST_C(config, instant_flag) {
    char *extras[1] = {"--instant"};
    fiw_config_t *pConfig = _parse_with(extras, 1);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_C(pConfig->instant);
    fiw_config_destroy(&pConfig);
}

TEST_C(config, timeout_zero_passes_through) {
    char *extras[1] = {"--timeout=0"};
    fiw_config_t *pConfig = _parse_with(extras, 1);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_EQUAL_C_INT(0, (int) pConfig->timeout_ms);
    fiw_config_destroy(&pConfig);
}

TEST_C(config, ael_target_parsed) {
    char *extras[1] = {"--ael=127.0.0.1:9000"};
    fiw_config_t *pConfig = _parse_with(extras, 1);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_EQUAL_C_INT(1, (int) pConfig->nAelTargets);
    if (pConfig->pAelTargets && pConfig->nAelTargets >= 1) {
        CHECK_EQUAL_C_STRING("127.0.0.1",
                             aoc_connection_get_ip(pConfig->pAelTargets[0]));
        CHECK_EQUAL_C_INT(9000, (int) aoc_connection_get_port(
                                     pConfig->pAelTargets[0]));
    }
    fiw_config_destroy(&pConfig);
}

TEST_C(config, repeated_ael_appends) {
    char *extras[2] = {"--ael=127.0.0.1:9000", "--ael=127.0.0.1:9001"};
    fiw_config_t *pConfig = _parse_with(extras, 2);
    CHECK_C(pConfig != NULL);
    if (!pConfig) {
        return;
    }
    CHECK_EQUAL_C_INT(2, (int) pConfig->nAelTargets);
    if (pConfig->pAelTargets && pConfig->nAelTargets == 2) {
        CHECK_EQUAL_C_INT(9000, (int) aoc_connection_get_port(
                                     pConfig->pAelTargets[0]));
        CHECK_EQUAL_C_INT(9001, (int) aoc_connection_get_port(
                                     pConfig->pAelTargets[1]));
    }
    fiw_config_destroy(&pConfig);
}

TEST_C(config, destroy_semantics) {
    /* NULL pointer and NULL pointer-to-pointer are no-ops */
    fiw_config_destroy(NULL);
    fiw_config_t *pNull = NULL;
    fiw_config_destroy(&pNull);
    CHECK_C(pNull == NULL);

    /* Destroy frees and NULLs the caller's pointer */
    fiw_config_t *pConfig = _parse_with(NULL, 0);
    CHECK_C(pConfig != NULL);
    fiw_config_destroy(&pConfig);
    CHECK_C(pConfig == NULL);
}

TEST_C(config, null_args) {
    char *argv[1] = {"crash_this_node_test"};
    int argc = 1;
    CHECK_C(fiw_config_create(NULL, argv) == NULL);
    CHECK_C(fiw_config_create(&argc, NULL) == NULL);
}