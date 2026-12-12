/**
 * @file test_ael_wire_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AEL wire C tests. TEST_C in a .c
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

TEST_GROUP_C_WRAPPER(wire)
{
    TEST_GROUP_C_SETUP_WRAPPER(wire)
    TEST_GROUP_C_TEARDOWN_WRAPPER(wire)
};

TEST_C_WRAPPER(wire, connect_roundtrip)
TEST_C_WRAPPER(wire, check_wait_recv)
TEST_C_WRAPPER(wire, disconnect_roundtrip)
TEST_C_WRAPPER(wire, failure_roundtrip)
TEST_C_WRAPPER(wire, checkpoint_roundtrip)
TEST_C_WRAPPER(wire, region_roundtrip)
TEST_C_WRAPPER(wire, send_message_roundtrip)
TEST_C_WRAPPER(wire, multi_drain)
TEST_C_WRAPPER(wire, recv_wait_timeout)
TEST_C_WRAPPER(wire, recv_message_untouched_on_timeout)
TEST_C_WRAPPER(wire, null_args)
TEST_C_WRAPPER(wire, recipient_errors)