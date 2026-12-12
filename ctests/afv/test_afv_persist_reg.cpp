/**
 * @file test_afv_persist_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AFV persistence C tests. TEST_C in a
 *        .c file only defines the wrapper function; CppUTest registers the
 *        actual test from this translation unit (TestHarness_c.h pattern).
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

TEST_GROUP_C_WRAPPER(persist)
{
    TEST_GROUP_C_SETUP_WRAPPER(persist)
    TEST_GROUP_C_TEARDOWN_WRAPPER(persist)
};

TEST_C_WRAPPER(persist, write_read_roundtrip)
TEST_C_WRAPPER(persist, read_latest)
TEST_C_WRAPPER(persist, read_missing)
TEST_C_WRAPPER(persist, write_invalid)
TEST_C_WRAPPER(persist, filename_layout)
TEST_C_WRAPPER(persist, rank_isolation)
TEST_C_WRAPPER(persist, corrupt_metadata)
TEST_C_WRAPPER(persist, group_wildcard_read)
TEST_C_WRAPPER(persist, read_latest_dashed_name)