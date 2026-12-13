/**
 * @file test_alg_tracking_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief C++ registration TU for the ALG tracking C tests. TEST_C in a .c
 *        file only defines the wrapper function; CppUTest registers the
 *        actual test from this translation unit (TestHarness_c.h pattern).
 *        The tracking group has no state, so no group setup/teardown
 *        wrappers are used (TEST_GROUP_C_WRAPPER would declare externs that
 *        do not exist).
 * @version 0.3
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

// No group state: plain group declaration (TEST() inherits from it), no
// setup/teardown wrappers.
TEST_GROUP(tracking) {};

TEST_C_WRAPPER(tracking, create_destroy)
TEST_C_WRAPPER(tracking, connect_basic)
TEST_C_WRAPPER(tracking, has_member)
TEST_C_WRAPPER(tracking, keyed_events)
TEST_C_WRAPPER(tracking, size_learning)
TEST_C_WRAPPER(tracking, run_reset_disconnect)
TEST_C_WRAPPER(tracking, origin_separation)
TEST_C_WRAPPER(tracking, tracker_cap)
TEST_C_WRAPPER(tracking, null_safety)