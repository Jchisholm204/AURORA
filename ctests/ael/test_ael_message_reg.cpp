/**
 * @file test_ael_message_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AEL message object C tests. TEST_C in
 *        a .c file only defines the wrapper function; CppUTest registers
 *        the actual test from this translation unit (TestHarness_c.h pattern).
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

TEST_GROUP_C_WRAPPER(message)
{
    TEST_GROUP_C_SETUP_WRAPPER(message)
    TEST_GROUP_C_TEARDOWN_WRAPPER(message)
};

TEST_C_WRAPPER(message, init_fields)
TEST_C_WRAPPER(message, init_event_message_copy)
TEST_C_WRAPPER(message, init_cli)
TEST_C_WRAPPER(message, init_bad_event)
TEST_C_WRAPPER(message, init_failure)
TEST_C_WRAPPER(message, init_numbered)
TEST_C_WRAPPER(message, create)
TEST_C_WRAPPER(message, finalize_invalid)
TEST_C_WRAPPER(message, finalize_crc_idempotent)
TEST_C_WRAPPER(message, unpack_origin)
TEST_C_WRAPPER(message, unpack_families)
TEST_C_WRAPPER(message, unpack_wrong_family)