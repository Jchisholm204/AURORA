/**
 * @file test_aoc_connection_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AOC connection C tests. TEST_C in a .c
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

TEST_GROUP_C_WRAPPER(connection)
{
    TEST_GROUP_C_SETUP_WRAPPER(connection)
    TEST_GROUP_C_TEARDOWN_WRAPPER(connection)
};

TEST_C_WRAPPER(connection, create_ip_valid)
TEST_C_WRAPPER(connection, create_ip_invalid)
TEST_C_WRAPPER(connection, create_hostname_localhost)
TEST_C_WRAPPER(connection, create_hostname_unknown)
TEST_C_WRAPPER(connection, getters_null_safe)
TEST_C_WRAPPER(connection, destroy_null_safe)