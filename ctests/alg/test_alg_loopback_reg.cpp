/**
 * @file test_alg_loopback_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief C++ registration TU for the ALG loopback C tests. TEST_C in a .c
 *        file only defines the wrapper function; CppUTest registers the
 *        actual test from this translation unit (TestHarness_c.h pattern).
 *        The loopback group has no state, so no group setup/teardown
 *        wrappers are used (TEST_GROUP_C_WRAPPER would declare externs that
 *        do not exist).
 * @version 0.2
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

// No group state: plain group declaration (TEST() inherits from it), no
// setup/teardown wrappers.
TEST_GROUP(loopback) {};

TEST_C_WRAPPER(loopback, udp_roundtrip)
TEST_C_WRAPPER(loopback, garbage_datagrams)
TEST_C_WRAPPER(loopback, member_flood)
TEST_C_WRAPPER(loopback, group_flood)