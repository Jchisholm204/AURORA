/**
 * @file test_fiw_wait_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief C++ registration TU for the FIW injection wait C tests. TEST_C in
 *        a .c file only defines the wrapper function; CppUTest registers
 *        the actual test from this translation unit (TestHarness_c.h
 *        pattern).
 * @version 0.1
 * @date Created: 2026-12-13
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

TEST_GROUP_C_WRAPPER(wait)
{
    TEST_GROUP_C_SETUP_WRAPPER(wait)
    TEST_GROUP_C_TEARDOWN_WRAPPER(wait)
};

TEST_C_WRAPPER(wait, fires_when_event_arrives)
TEST_C_WRAPPER(wait, fires_when_all_ranks_complete)
TEST_C_WRAPPER(wait, times_out_without_event)
TEST_C_WRAPPER(wait, notifies_all_targets)