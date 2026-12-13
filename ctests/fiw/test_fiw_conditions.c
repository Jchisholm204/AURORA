/**
 * @file test_fiw_conditions.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief FIW pre-injection condition check tests: user level injections
 *        always pass, root requiring injections follow the euid.
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "fiw/fiw.h"

#include <CppUTest/TestHarness_c.h>

#include <unistd.h>

TEST_GROUP_C_SETUP(conditions) { }
TEST_GROUP_C_TEARDOWN(conditions) { }

TEST_C(conditions, user_level_always_passes) {
    /* Nofail style injections need no root, whoever runs them */
    CHECK_C(fiw_check_conditions(false));
}

TEST_C(conditions, sudo_required_follows_euid) {
    /* Root runs node crashing injections fine; everyone else is rejected */
    bool expected = (geteuid() == 0);
    CHECK_EQUAL_C_BOOL(expected, fiw_check_conditions(true));
}