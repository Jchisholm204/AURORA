/**
 * @file test_afv_metadata_reg.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief C++ registration TU for the AFV metadata C tests. The metadata
 *        group has no state, so no group setup/teardown wrappers are used
 *        (TEST_GROUP_C_WRAPPER would declare externs that do not exist).
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#include "CppUTest/TestHarness.h"
#include "CppUTest/TestHarness_c.h"

// No group state: plain group declaration (TEST() inherits from it), no
// setup/teardown wrappers.
TEST_GROUP(metadata) {};

TEST_C_WRAPPER(metadata, create_fields)
TEST_C_WRAPPER(metadata, size_consistency)
TEST_C_WRAPPER(metadata, set_version)
TEST_C_WRAPPER(metadata, set_name)
TEST_C_WRAPPER(metadata, add_region_ok)
TEST_C_WRAPPER(metadata, add_region_invalid)
TEST_C_WRAPPER(metadata, add_region_capacity)
TEST_C_WRAPPER(metadata, add_region_duplicate)
TEST_C_WRAPPER(metadata, get_region_lookup)
TEST_C_WRAPPER(metadata, verify_rejects)
TEST_C_WRAPPER(metadata, check_match)
TEST_C_WRAPPER(metadata, set_name_overlength_rejected)