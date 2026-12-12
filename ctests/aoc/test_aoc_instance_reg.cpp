/**
 * @file test_aoc_instance_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AOC instance C tests. TEST_C in a .c
 *        file only defines the wrapper function; CppUTest registers the
 *        actual test from this translation unit (TestHarness_c.h pattern).
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

TEST_GROUP_C_WRAPPER(instance)
{
    TEST_GROUP_C_SETUP_WRAPPER(instance)
    TEST_GROUP_C_TEARDOWN_WRAPPER(instance)
};

TEST_C_WRAPPER(instance, create_destroy)
TEST_C_WRAPPER(instance, create_null_path)
TEST_C_WRAPPER(instance, create_null_clients)
TEST_C_WRAPPER(instance, create_zero_group_size)
TEST_C_WRAPPER(instance, defaults)
TEST_C_WRAPPER(instance, watchdog_zero_disables)
TEST_C_WRAPPER(instance, clients_clamp)
TEST_C_WRAPPER(instance, are_auto_discover_null)
TEST_C_WRAPPER(instance, attach_roundtrip)
TEST_C_WRAPPER(instance, attach_truncated_rejected)
TEST_C_WRAPPER(instance, destroy_null_safe)
