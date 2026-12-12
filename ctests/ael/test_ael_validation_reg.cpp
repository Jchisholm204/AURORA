/**
 * @file test_ael_validation_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AEL validation C tests. TEST_C in a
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

TEST_GROUP_C_WRAPPER(validation)
{
    TEST_GROUP_C_SETUP_WRAPPER(validation)
    TEST_GROUP_C_TEARDOWN_WRAPPER(validation)
};

TEST_C_WRAPPER(validation, wrong_size)
TEST_C_WRAPPER(validation, bad_crc)
TEST_C_WRAPPER(validation, bad_event)
TEST_C_WRAPPER(validation, bad_origin)
TEST_C_WRAPPER(validation, validation_order)
TEST_C_WRAPPER(validation, force_terminate_strings)
TEST_C_WRAPPER(validation, empty_strings_ok)