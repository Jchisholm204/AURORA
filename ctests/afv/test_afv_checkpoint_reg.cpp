/**
 * @file test_afv_checkpoint_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AFV checkpoint C tests. TEST_C in a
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

TEST_GROUP_C_WRAPPER(checkpoint)
{
    TEST_GROUP_C_SETUP_WRAPPER(checkpoint)
    TEST_GROUP_C_TEARDOWN_WRAPPER(checkpoint)
};

TEST_C_WRAPPER(checkpoint, create_write_close_read)
TEST_C_WRAPPER(checkpoint, create_invalid)
TEST_C_WRAPPER(checkpoint, close_unfilled_refused)
TEST_C_WRAPPER(checkpoint, write_overflow_clamps)
TEST_C_WRAPPER(checkpoint, read_overflow_clamps)
TEST_C_WRAPPER(checkpoint, head_tracking)
TEST_C_WRAPPER(checkpoint, regions_lists)
TEST_C_WRAPPER(checkpoint, find_index_errors)
TEST_C_WRAPPER(checkpoint, accessors_null_safe)
TEST_C_WRAPPER(checkpoint, multi_version)
TEST_C_WRAPPER(checkpoint, zero_region_checkpoint)
TEST_C_WRAPPER(checkpoint, create_overlength_name_rejected)
TEST_C_WRAPPER(checkpoint, ec_flag_roundtrip)
TEST_C_WRAPPER(checkpoint, negative_group_id_roundtrip)