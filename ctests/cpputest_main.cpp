/**
 * @file cpputest_main.cpp
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief Shared CppUTest entry point for all correctness binaries.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 *
 * CppUTest's runner is C++, so each test binary links this one translation
 * unit. Test bodies themselves are pure C (TEST_C / CHECK_C). Shared by
 * every suite under ctests/ — compile it in, never copy it.
 */

#include "CppUTest/CommandLineTestRunner.h"

int main(int argc, char **argv) {
    return CommandLineTestRunner::RunAllTests(argc, argv);
}