/**
 * @file test_aoc_toml_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AOC TOML-loading C tests. TEST_C in a
 *        .c file only defines the wrapper function; CppUTest registers the
 *        actual test from this translation unit (TestHarness_c.h pattern).
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

TEST_GROUP_C_WRAPPER(toml)
{
    TEST_GROUP_C_SETUP_WRAPPER(toml)
    TEST_GROUP_C_TEARDOWN_WRAPPER(toml)
};

TEST_C_WRAPPER(toml, load_full)
TEST_C_WRAPPER(toml, load_minimal_defaults)
TEST_C_WRAPPER(toml, load_watchdog_zero)
TEST_C_WRAPPER(toml, load_missing_file)
TEST_C_WRAPPER(toml, load_bad_toml)
TEST_C_WRAPPER(toml, load_wrong_type_rejected)
TEST_C_WRAPPER(toml, load_too_many_loggers)
TEST_C_WRAPPER(toml, load_hostname_logger)
TEST_C_WRAPPER(toml, load_hostname_fallback)
