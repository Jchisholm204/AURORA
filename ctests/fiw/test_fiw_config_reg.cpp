/**
 * @file test_fiw_config_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief C++ registration TU for the FIW config C tests. TEST_C in a .c
 *        file only defines the wrapper function; CppUTest registers the
 *        actual test from this translation unit (TestHarness_c.h pattern).
 * @version 0.2
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

TEST_GROUP_C_WRAPPER(config)
{
    TEST_GROUP_C_SETUP_WRAPPER(config)
    TEST_GROUP_C_TEARDOWN_WRAPPER(config)
};

TEST_C_WRAPPER(config, required_parsed)
TEST_C_WRAPPER(config, arguments_in_any_order)
TEST_C_WRAPPER(config, defaults_applied)
TEST_C_WRAPPER(config, missing_required_returns_null)
TEST_C_WRAPPER(config, invalid_required_values)
TEST_C_WRAPPER(config, invalid_optional_values)
TEST_C_WRAPPER(config, negative_id_means_latest)
TEST_C_WRAPPER(config, instant_flag)
TEST_C_WRAPPER(config, timeout_zero_passes_through)
TEST_C_WRAPPER(config, ael_target_parsed)
TEST_C_WRAPPER(config, repeated_ael_appends)
TEST_C_WRAPPER(config, destroy_semantics)
TEST_C_WRAPPER(config, null_args)