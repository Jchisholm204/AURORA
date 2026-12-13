/**
 * @file test_afv_instance_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AFV instance C tests. TEST_C in a .c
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
TEST_C_WRAPPER(instance, create_missing_dir)
TEST_C_WRAPPER(instance, get_rank)
TEST_C_WRAPPER(instance, destroy_null_safe)
TEST_C_WRAPPER(instance, destroy_with_open_checkpoint_keeps_handle)