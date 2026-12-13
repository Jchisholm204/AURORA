/**
 * @file test_ael_clientserver_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AEL clientserver C tests. TEST_C in a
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

TEST_GROUP_C_WRAPPER(clientserver)
{
    TEST_GROUP_C_SETUP_WRAPPER(clientserver)
    TEST_GROUP_C_TEARDOWN_WRAPPER(clientserver)
};

TEST_C_WRAPPER(clientserver, exchange_all_families)
TEST_C_WRAPPER(clientserver, multi_client)