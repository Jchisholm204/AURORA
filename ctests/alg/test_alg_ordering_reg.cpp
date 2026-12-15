/**
 * @file test_alg_ordering_reg.cpp
 * @author Connor Leung (https://github.com/connor-leung)
 * @author Claude Opus 5.5 (claude-opus-5-5) Claude Code
 * @brief C++ registration TU for the ALG arrival-order C tests (see
 *        test_alg_tracking_reg.cpp for why the TEST_C bodies need this TU).
 *        The ordering group has no state, so no setup/teardown wrappers.
 * @version 0.2
 * @date Created: 2026-12-15
 * @modified Last Modified: 2026-12-15
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

TEST_GROUP(ordering){};

TEST_C_WRAPPER(ordering, single_run_permutations)
TEST_C_WRAPPER(ordering, single_run_duplicates)
TEST_C_WRAPPER(ordering, progress_is_monotonic)
TEST_C_WRAPPER(ordering, events_before_size_known)
TEST_C_WRAPPER(ordering, full_run_permutations)
TEST_C_WRAPPER(ordering, late_connect_after_disconnect)
TEST_C_WRAPPER(ordering, relaunch_event_before_connect)
TEST_C_WRAPPER(ordering, relaunch_permutations)
TEST_C_WRAPPER(ordering, relaunch_to_completion_permutations)
TEST_C_WRAPPER(ordering, full_run_interleaved)
TEST_C_WRAPPER(ordering, relaunch_interleaved)
TEST_C_WRAPPER(ordering, relaunch_to_completion_interleaved)
TEST_C_WRAPPER(ordering, fiw_timeout_permutations)
TEST_C_WRAPPER(ordering, fiw_timeout_interleaved)
